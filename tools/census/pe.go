// SPDX-License-Identifier: LGPL-2.1-or-later

package main

import (
	"bytes"
	"encoding/binary"
	"errors"
	"fmt"
	"os"
	"strings"
)

// Import is one imported symbol (regular or delay).
type Import struct {
	DLL     string
	Name    string
	Ordinal int
	HasOrd  bool
	Delay   bool
}

// FileReport is the census of one executable file.
type FileReport struct {
	Path             string
	Format           string // "pe" or "ne"
	Machine          string
	Subsystem        string
	SubsystemVersion string
	Threads          bool
	DDraw            bool
	DSound           bool
	Imports          []Import
}

// Report is the census of one game (one or more PE files).
type Report struct {
	Game  string
	Files []FileReport
}

type section struct {
	va     uint32
	vsize  uint32
	raw    uint32
	rawPtr uint32
}

var peSig = []byte{0x50, 0x45, 0x00, 0x00}

// censusFile parses one PE32 file and returns its report.
func censusFile(path string) (*FileReport, error) {
	data, err := os.ReadFile(path)
	if err != nil {
		return nil, err
	}
	f, err := censusPE(data, path)
	if err != nil {
		return nil, err
	}
	f.Format = "pe"
	return f, nil
}

// isNE reports whether data is a 16-bit NE executable: an MZ header whose
// e_lfanew points at an "NE" signature.
func isNE(data []byte) bool {
	if len(data) < 0x42 || data[0] != 'M' || data[1] != 'Z' {
		return false
	}
	off := int(binary.LittleEndian.Uint32(data[0x3C:0x40]))
	if off+2 > len(data) {
		return false
	}
	return data[off] == 'N' && data[off+1] == 'E'
}

// censusPE parses one PE32 file from data and returns its report.
func censusPE(data []byte, path string) (*FileReport, error) {
	le := binary.LittleEndian
	if len(data) < 0x40 || string(data[0:2]) != "MZ" {
		return nil, fmt.Errorf("%s: not a PE file (no MZ header)", path)
	}
	peOff := int(le.Uint32(data[0x3C:0x40]))
	if peOff+24 > len(data) || !bytes.Equal(data[peOff:peOff+4], peSig) {
		return nil, fmt.Errorf("%s: not a PE file (no PE signature)", path)
	}
	coff := peOff + 4
	machine := le.Uint16(data[coff : coff+2])
	nsec := int(le.Uint16(data[coff+2 : coff+4]))
	optSize := int(le.Uint16(data[coff+16 : coff+18]))
	optOff := coff + 20
	if optOff+96 > len(data) {
		return nil, fmt.Errorf("%s: truncated optional header", path)
	}
	if le.Uint16(data[optOff:optOff+2]) != 0x10b {
		return nil, fmt.Errorf("%s: not a PE32 file (magic %#x)", path, le.Uint16(data[optOff:optOff+2]))
	}
	majorSub := le.Uint16(data[optOff+48 : optOff+50])
	minorSub := le.Uint16(data[optOff+50 : optOff+52])
	subsystem := le.Uint16(data[optOff+68 : optOff+70])
	numRva := int(le.Uint32(data[optOff+92 : optOff+96]))
	ddOff := optOff + 96

	secOff := optOff + optSize
	var secs []section
	for i := 0; i < nsec; i++ {
		o := secOff + i*40
		if o+40 > len(data) {
			return nil, fmt.Errorf("%s: truncated section headers", path)
		}
		secs = append(secs, section{
			va:     le.Uint32(data[o+12 : o+16]),
			vsize:  le.Uint32(data[o+8 : o+12]),
			raw:    le.Uint32(data[o+16 : o+20]),
			rawPtr: le.Uint32(data[o+20 : o+24]),
		})
	}

	var imports []Import
	if numRva > 1 {
		impVA, impSize := dataDir(data, ddOff, 1)
		if impVA != 0 {
			impOff, err := rvaToOff(impVA, secs, data)
			if err != nil {
				return nil, fmt.Errorf("%s: import directory: %v", path, err)
			}
			imps, err := parseImportTable(data, secs, impOff, int(impSize), false)
			if err != nil {
				return nil, fmt.Errorf("%s: import directory: %v", path, err)
			}
			imports = append(imports, imps...)
		}
	}
	if numRva > 13 {
		dVA, dSize := dataDir(data, ddOff, 13)
		if dVA != 0 {
			dOff, err := rvaToOff(dVA, secs, data)
			if err != nil {
				return nil, fmt.Errorf("%s: delay-import directory: %v", path, err)
			}
			imps, err := parseDelayTable(data, secs, dOff, int(dSize))
			if err != nil {
				return nil, fmt.Errorf("%s: delay-import directory: %v", path, err)
			}
			imports = append(imports, imps...)
		}
	}

	names := map[string]bool{}
	for _, im := range imports {
		if !im.HasOrd {
			names[im.Name] = true
		}
	}
	rep := &FileReport{
		Path:             path,
		Machine:          machineName(machine),
		Subsystem:        subsystemName(subsystem),
		SubsystemVersion: fmt.Sprintf("%d.%d", majorSub, minorSub),
		Threads:          names["CreateThread"] || names["_beginthread"] || names["_beginthreadex"],
		DDraw:            names["DirectDrawCreate"] || names["DirectDrawCreateEx"],
		DSound:           names["DirectSoundCreate"] || names["DirectSoundCreate8"],
		Imports:          imports,
	}
	return rep, nil
}

func dataDir(data []byte, ddOff, idx int) (uint32, uint32) {
	le := binary.LittleEndian
	o := ddOff + 8*idx
	if o+8 > len(data) {
		return 0, 0
	}
	return le.Uint32(data[o : o+4]), le.Uint32(data[o+4 : o+8])
}

func rvaToOff(rva uint32, secs []section, data []byte) (int, error) {
	for _, s := range secs {
		end := s.va + uint32(max(int(s.vsize), int(s.raw)))
		if rva >= s.va && rva < end {
			o := int(s.rawPtr) + int(rva-s.va)
			if o >= len(data) {
				return 0, fmt.Errorf("rva 0x%x maps outside file", rva)
			}
			return o, nil
		}
	}
	return 0, fmt.Errorf("rva 0x%x not in any section", rva)
}

func cstr(data []byte, off int) (string, error) {
	if off < 0 || off >= len(data) {
		return "", errors.New("string offset out of range")
	}
	for i := off; i < len(data); i++ {
		if data[i] == 0 {
			return string(data[off:i]), nil
		}
	}
	return "", errors.New("unterminated string")
}

// parseImportTable walks IMAGE_IMPORT_DESCRIPTOR entries and their thunk
// tables. The ordinal flag is bit 31 of a 32-bit thunk.
func parseImportTable(data []byte, secs []section, off, size int, delay bool) ([]Import, error) {
	le := binary.LittleEndian
	var out []Import
	end := off + size
	for o := off; o+20 <= end; o += 20 {
		if o+20 > len(data) {
			return nil, errors.New("truncated import descriptor")
		}
		oft := le.Uint32(data[o : o+4])
		nameRVA := le.Uint32(data[o+12 : o+16])
		ft := le.Uint32(data[o+16 : o+20])
		if oft == 0 && nameRVA == 0 && ft == 0 {
			break
		}
		if nameRVA == 0 {
			continue
		}
		dll, err := nameAt(data, secs, nameRVA)
		if err != nil {
			return nil, err
		}
		thunkRVA := oft
		if thunkRVA == 0 {
			thunkRVA = ft
		}
		if thunkRVA == 0 {
			continue
		}
		imps, err := parseThunkTable(data, secs, thunkRVA, dll, delay)
		if err != nil {
			return nil, err
		}
		out = append(out, imps...)
	}
	return out, nil
}

// parseDelayTable walks IMAGE_DELAYDESCR entries (40 bytes each).
func parseDelayTable(data []byte, secs []section, off, size int) ([]Import, error) {
	le := binary.LittleEndian
	var out []Import
	end := off + size
	for o := off; o+40 <= end; o += 40 {
		if o+40 > len(data) {
			return nil, errors.New("truncated delay descriptor")
		}
		nameRVA := le.Uint32(data[o+4 : o+8])
		thunkRVA := le.Uint32(data[o+24 : o+28])
		if nameRVA == 0 && thunkRVA == 0 {
			break
		}
		if nameRVA == 0 {
			continue
		}
		dll, err := nameAt(data, secs, nameRVA)
		if err != nil {
			return nil, err
		}
		if thunkRVA == 0 {
			continue
		}
		imps, err := parseThunkTable(data, secs, thunkRVA, dll, true)
		if err != nil {
			return nil, err
		}
		out = append(out, imps...)
	}
	return out, nil
}

func nameAt(data []byte, secs []section, rva uint32) (string, error) {
	o, err := rvaToOff(rva, secs, data)
	if err != nil {
		return "", err
	}
	return cstr(data, o)
}

func parseThunkTable(data []byte, secs []section, rva uint32, dll string, delay bool) ([]Import, error) {
	le := binary.LittleEndian
	o, err := rvaToOff(rva, secs, data)
	if err != nil {
		return nil, err
	}
	dll = strings.ToUpper(dll)
	var out []Import
	for {
		if o+4 > len(data) {
			return nil, errors.New("truncated thunk table")
		}
		v := le.Uint32(data[o : o+4])
		if v == 0 {
			break
		}
		if v&0x80000000 != 0 {
			out = append(out, Import{DLL: dll, Ordinal: int(v & 0x7FFFFFFF), HasOrd: true, Delay: delay})
		} else {
			// IMAGE_IMPORT_BY_NAME: 2-byte Hint, then the name.
			bo, err := rvaToOff(v, secs, data)
			if err != nil {
				return nil, err
			}
			if bo+2 >= len(data) {
				return nil, errors.New("truncated import-by-name")
			}
			name, err := cstr(data, bo+2)
			if err != nil {
				return nil, err
			}
			out = append(out, Import{DLL: dll, Name: name, Delay: delay})
		}
		o += 4
	}
	return out, nil
}

func machineName(m uint16) string {
	switch m {
	case 0x14c:
		return "i386"
	case 0x8664:
		return "x86-64"
	case 0xaa64:
		return "arm64"
	case 0x1c0:
		return "ia64"
	case 0x200:
		return "powerpc"
	case 0x1c:
		return "mips"
	default:
		return fmt.Sprintf("0x%x", m)
	}
}

func subsystemName(s uint16) string {
	switch s {
	case 1:
		return "native"
	case 2:
		return "gui"
	case 3:
		return "console"
	case 5:
		return "posix-cui"
	case 7:
		return "posix-gui"
	default:
		return fmt.Sprintf("%d", s)
	}
}

// buildReport censuses all files for one game. A 16-bit NE file becomes an
// entry with only path and format; any other non-PE file is reported on
// stderr and skipped. It fails only if no file could be read.
func buildReport(game string, files []string) (*Report, error) {
	rep := &Report{Game: game}
	read := 0
	for _, p := range files {
		data, err := os.ReadFile(p)
		if err != nil {
			fmt.Fprintf(os.Stderr, "census: skip %s: %v\n", p, err)
			continue
		}
		if isNE(data) {
			rep.Files = append(rep.Files, FileReport{Path: p, Format: "ne"})
			read++
			continue
		}
		f, err := censusPE(data, p)
		if err != nil {
			fmt.Fprintf(os.Stderr, "census: skip %s: %v\n", p, err)
			continue
		}
		f.Format = "pe"
		rep.Files = append(rep.Files, *f)
		read++
	}
	if read == 0 {
		return nil, errors.New("no file could be read")
	}
	return rep, nil
}

// render writes the report in the exact TOML format required.
func render(r *Report) string {
	var b strings.Builder
	fmt.Fprintf(&b, "game = %q\n", r.Game)
	for _, f := range r.Files {
		renderExe(&b, f)
	}
	return b.String()
}

// renderExe appends one [[exe]] entry. NE entries carry only path and
// format; PE entries carry the full census with format as the second key.
func renderExe(b *strings.Builder, f FileReport) {
	b.WriteString("\n[[exe]]\n")
	fmt.Fprintf(b, "path = %q\n", f.Path)
	if f.Format == "ne" {
		b.WriteString("format = \"ne\"\n")
		return
	}
	b.WriteString("format = \"pe\"\n")
	fmt.Fprintf(b, "machine = %q\n", f.Machine)
	fmt.Fprintf(b, "subsystem = %q\n", f.Subsystem)
	fmt.Fprintf(b, "subsystem_version = %q\n", f.SubsystemVersion)
	fmt.Fprintf(b, "threads = %t\n", f.Threads)
	fmt.Fprintf(b, "ddraw = %t\n", f.DDraw)
	fmt.Fprintf(b, "dsound = %t\n", f.DSound)
	if len(f.Imports) == 0 {
		b.WriteString("imports = []\n")
		return
	}
	b.WriteString("imports = [\n")
	for _, im := range f.Imports {
		if im.HasOrd {
			fmt.Fprintf(b, "  { dll = %q, ordinal = %d },\n", im.DLL, im.Ordinal)
		} else {
			fmt.Fprintf(b, "  { dll = %q, name = %q },\n", im.DLL, im.Name)
		}
	}
	b.WriteString("]\n")
}
