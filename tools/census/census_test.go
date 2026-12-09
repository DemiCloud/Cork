// SPDX-License-Identifier: LGPL-2.1-or-later

package main

import (
	"encoding/binary"
	"fmt"
	"os"
	"path/filepath"
	"testing"
)

func TestAppExeImports(t *testing.T) {
	f, err := censusFile("testdata/app.exe")
	if err != nil {
		t.Fatal(err)
	}
	if len(f.Imports) != 3 {
		t.Fatalf("got %d imports: %+v", len(f.Imports), f.Imports)
	}
	want := []Import{
		{DLL: "KERNEL32.DLL", Name: "CreateThread"},
		{DLL: "KERNEL32.DLL", Name: "GetTickCount"},
		{DLL: "K32TEST.DLL", Ordinal: 2, HasOrd: true},
	}
	for i := range want {
		if f.Imports[i] != want[i] {
			t.Errorf("import[%d] = %+v, want %+v", i, f.Imports[i], want[i])
		}
	}
	if !f.Threads {
		t.Error("threads = false, want true")
	}
	if f.DDraw {
		t.Error("ddraw = true, want false")
	}
	if f.DSound {
		t.Error("dsound = true, want false")
	}
	if f.Subsystem != "console" {
		t.Errorf("subsystem = %q, want console", f.Subsystem)
	}
	if f.SubsystemVersion != "4.0" {
		t.Errorf("subsystem_version = %q, want 4.0", f.SubsystemVersion)
	}
	if f.Machine != "i386" {
		t.Errorf("machine = %q, want i386", f.Machine)
	}
	if f.Format != "pe" {
		t.Errorf("format = %q, want pe", f.Format)
	}
}

func TestK32TestNoImports(t *testing.T) {
	f, err := censusFile("testdata/k32test.dll")
	if err != nil {
		t.Fatal(err)
	}
	if len(f.Imports) != 0 {
		t.Fatalf("got imports: %+v", f.Imports)
	}
	if f.Threads || f.DDraw || f.DSound {
		t.Error("threads/ddraw/dsound should all be false")
	}
}

func TestNonPE(t *testing.T) {
	p := filepath.Join(t.TempDir(), "junk.txt")
	if err := os.WriteFile(p, []byte("hello, not a PE"), 0o644); err != nil {
		t.Fatal(err)
	}
	if _, err := censusFile(p); err == nil {
		t.Fatal("expected error for non-PE file")
	}
}

// TestTruncatedPrefixesNoPanic feeds every prefix of the testdata PEs to the
// parser and requires that it never panics: each length must yield either a
// report or an error.
func TestTruncatedPrefixesNoPanic(t *testing.T) {
	for _, name := range []string{"testdata/app.exe", "testdata/k32test.dll"} {
		data, err := os.ReadFile(name)
		if err != nil {
			t.Fatal(err)
		}
		p := filepath.Join(t.TempDir(), "trunc")
		for n := 0; n <= len(data); n++ {
			if err := os.WriteFile(p, data[:n], 0o644); err != nil {
				t.Fatal(err)
			}
			_, _ = censusFile(p) // must not panic
		}
	}
}

func TestRenderExact(t *testing.T) {
	f, err := censusFile("testdata/app.exe")
	if err != nil {
		t.Fatal(err)
	}
	f.Path = "app.exe"
	rep := &Report{Game: "NAME", Files: []FileReport{*f}}
	got := render(rep)
	want := `game = "NAME"

[[exe]]
path = "app.exe"
format = "pe"
machine = "i386"
subsystem = "console"
subsystem_version = "4.0"
threads = true
ddraw = false
dsound = false
imports = [
  { dll = "KERNEL32.DLL", name = "CreateThread" },
  { dll = "KERNEL32.DLL", name = "GetTickCount" },
  { dll = "K32TEST.DLL", ordinal = 2 },
]
`
	if got != want {
		t.Errorf("render mismatch:\n--- got ---\n%s--- want ---\n%s", got, want)
	}
}

// writeNE writes a minimal 16-bit NE file: "MZ" header, e_lfanew = 0x40,
// "NE" at 0x40, padded to 128 bytes.
func writeNE(t *testing.T, path string) {
	t.Helper()
	data := make([]byte, 128)
	data[0], data[1] = 'M', 'Z'
	binary.LittleEndian.PutUint32(data[0x3C:], 0x40)
	data[0x40], data[0x41] = 'N', 'E'
	if err := os.WriteFile(path, data, 0o644); err != nil {
		t.Fatal(err)
	}
}

func TestNEEntry(t *testing.T) {
	p := filepath.Join(t.TempDir(), "old.exe")
	writeNE(t, p)
	rep, err := buildReport("NAME", []string{p})
	if err != nil {
		t.Fatal(err)
	}
	if len(rep.Files) != 1 {
		t.Fatalf("got %d files: %+v", len(rep.Files), rep.Files)
	}
	f := rep.Files[0]
	if f.Path != p || f.Format != "ne" {
		t.Fatalf("entry = %+v, want path %q format ne", f, p)
	}
	if f.Machine != "" || f.Subsystem != "" || f.SubsystemVersion != "" ||
		f.Threads || f.DDraw || f.DSound || len(f.Imports) != 0 {
		t.Fatalf("NE entry has extra keys: %+v", f)
	}
	want := fmt.Sprintf("game = \"NAME\"\n\n[[exe]]\npath = %q\nformat = \"ne\"\n", p)
	if got := render(rep); got != want {
		t.Errorf("render mismatch:\n--- got ---\n%s--- want ---\n%s", got, want)
	}
}

func TestSkipNonPE(t *testing.T) {
	dir := t.TempDir()
	junk := filepath.Join(dir, "junk.txt")
	if err := os.WriteFile(junk, []byte("hello, not a PE"), 0o644); err != nil {
		t.Fatal(err)
	}
	// A skipped file must not abort the run when another file succeeds.
	rep, err := buildReport("NAME", []string{junk, "testdata/app.exe"})
	if err != nil {
		t.Fatal(err)
	}
	if len(rep.Files) != 1 {
		t.Fatalf("got %d files: %+v", len(rep.Files), rep.Files)
	}
	if rep.Files[0].Format != "pe" {
		t.Fatalf("entry = %+v, want format pe", rep.Files[0])
	}
	// But no file readable at all is an error.
	if _, err := buildReport("NAME", []string{junk}); err == nil {
		t.Fatal("expected error when no file could be read")
	}
	// A missing file is skipped too.
	if _, err := buildReport("NAME", []string{filepath.Join(dir, "nope.exe")}); err == nil {
		t.Fatal("expected error for missing file")
	}
}

func TestRenderCombined(t *testing.T) {
	f, err := censusFile("testdata/app.exe")
	if err != nil {
		t.Fatal(err)
	}
	f.Path = "app.exe"
	tc := &treeCensus{Files: 4, LongNames: 1, Examples: []string{"very long name.txt"}}
	got := renderCombined("NAME", tc, []FileReport{*f})
	want := `game = "NAME"

files = 4
long_names = 1
long_name_examples = [
  "very long name.txt",
]

[[exe]]
path = "app.exe"
format = "pe"
machine = "i386"
subsystem = "console"
subsystem_version = "4.0"
threads = true
ddraw = false
dsound = false
imports = [
  { dll = "KERNEL32.DLL", name = "CreateThread" },
  { dll = "KERNEL32.DLL", name = "GetTickCount" },
  { dll = "K32TEST.DLL", ordinal = 2 },
]
`
	if got != want {
		t.Errorf("render mismatch:\n--- got ---\n%s--- want ---\n%s", got, want)
	}
}

func writeTOML(t *testing.T, dir, name, content string) {
	t.Helper()
	if err := os.WriteFile(filepath.Join(dir, name), []byte(content), 0o644); err != nil {
		t.Fatal(err)
	}
}

func TestSummary(t *testing.T) {
	dir := t.TempDir()
	writeTOML(t, dir, "alpha.toml", `game = "alpha"

[[exe]]
path = "a.exe"
machine = "i386"
subsystem = "console"
subsystem_version = "4.0"
threads = true
ddraw = false
dsound = false
imports = [
  { dll = "KERNEL32.DLL", name = "CreateThread" },
  { dll = "K32TEST.DLL", ordinal = 2 },
]
`)
	writeTOML(t, dir, "beta.toml", `game = "beta"

[[exe]]
path = "b.exe"
machine = "i386"
subsystem = "console"
subsystem_version = "4.0"
threads = false
ddraw = false
dsound = false
imports = [
  { dll = "KERNEL32.DLL", name = "CreateThread" },
  { dll = "DDRAW.DLL", name = "DirectDrawCreate" },
]
`)
	if err := runSummary(dir); err != nil {
		t.Fatal(err)
	}
	data, err := os.ReadFile(filepath.Join(dir, "summary.csv"))
	if err != nil {
		t.Fatal(err)
	}
	want := "dll,function,games\n" +
		"KERNEL32.DLL,CreateThread,2\n" +
		"DDRAW.DLL,DirectDrawCreate,1\n" +
		"K32TEST.DLL,#2,1\n"
	if string(data) != want {
		t.Errorf("summary.csv =\n%s\nwant:\n%s", data, want)
	}
}

func TestSummaryDistinctGames(t *testing.T) {
	dir := t.TempDir()
	writeTOML(t, dir, "alpha.toml", `game = "alpha"

[[exe]]
path = "a1.exe"
machine = "i386"
subsystem = "console"
subsystem_version = "4.0"
threads = true
ddraw = false
dsound = false
imports = [
  { dll = "KERNEL32.DLL", name = "CreateThread" },
]

[[exe]]
path = "a2.exe"
machine = "i386"
subsystem = "console"
subsystem_version = "4.0"
threads = false
ddraw = false
dsound = false
imports = [
  { dll = "KERNEL32.DLL", name = "CreateThread" },
  { dll = "DSOUND.DLL", ordinal = 3 },
]
`)
	if err := runSummary(dir); err != nil {
		t.Fatal(err)
	}
	data, err := os.ReadFile(filepath.Join(dir, "summary.csv"))
	if err != nil {
		t.Fatal(err)
	}
	want := "dll,function,games\n" +
		"DSOUND.DLL,#3,1\n" +
		"KERNEL32.DLL,CreateThread,1\n"
	if string(data) != want {
		t.Errorf("summary.csv =\n%s\nwant:\n%s", data, want)
	}
}

func TestSummaryIgnoresNE(t *testing.T) {
	dir := t.TempDir()
	writeTOML(t, dir, "alpha.toml", `game = "alpha"

[[exe]]
path = "old.exe"
format = "ne"

[[exe]]
path = "a.exe"
format = "pe"
machine = "i386"
subsystem = "console"
subsystem_version = "4.0"
threads = true
ddraw = false
dsound = false
imports = [
  { dll = "KERNEL32.DLL", name = "CreateThread" },
]
`)
	if err := runSummary(dir); err != nil {
		t.Fatal(err)
	}
	data, err := os.ReadFile(filepath.Join(dir, "summary.csv"))
	if err != nil {
		t.Fatal(err)
	}
	want := "dll,function,games\n" +
		"KERNEL32.DLL,CreateThread,1\n"
	if string(data) != want {
		t.Errorf("summary.csv =\n%s\nwant:\n%s", data, want)
	}
}
