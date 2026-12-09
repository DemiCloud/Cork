// SPDX-License-Identifier: LGPL-2.1-or-later

package main

import (
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"sort"
	"strconv"
	"strings"
)

// baseName returns the last path component of p, handling both forward and
// back slashes (census records paths with forward slashes).
func baseName(p string) string {
	if i := strings.LastIndexAny(p, "/\\"); i >= 0 {
		return p[i+1:]
	}
	return p
}

// runSummary reads every DIR/*.toml written by census and writes
// DIR/summary.csv with header dll,function,games, DIR/summary-dlls.csv
// with header dll,functions,games and DIR/summary-games.csv with header
// game,pe,ne,ne_only. NE entries are ignored for imports. Imports of a DLL
// that the game ships itself (an [[exe]] path) are not runtime needs and are
// skipped in both outputs.
func runSummary(dir string) error {
	entries, err := os.ReadDir(dir)
	if err != nil {
		return err
	}
	type row struct {
		dll   string
		fn    string
		games map[string]bool
	}
	rows := map[string]*row{}
	type gameRow struct {
		game   string
		pe, ne int
	}
	var games []gameRow
	for _, e := range entries {
		if e.IsDir() || !strings.HasSuffix(e.Name(), ".toml") {
			continue
		}
		data, err := os.ReadFile(filepath.Join(dir, e.Name()))
		if err != nil {
			return err
		}
		rep, err := parseTOML(string(data))
		if err != nil {
			return fmt.Errorf("%s: %v", e.Name(), err)
		}
		// DLLs the game ships itself: upper-cased base names of its [[exe]] paths.
		own := map[string]bool{}
		for _, f := range rep.Files {
			own[strings.ToUpper(baseName(f.Path))] = true
		}
		g := gameRow{game: rep.Game}
		for _, f := range rep.Files {
			if f.Format == "ne" {
				g.ne++
			} else {
				g.pe++
			}
		}
		games = append(games, g)
		for _, f := range rep.Files {
			if f.Format == "ne" {
				continue
			}
			for _, im := range f.Imports {
				if own[strings.ToUpper(im.DLL)] {
					continue
				}
				fn := im.Name
				if im.HasOrd {
					fn = "#" + strconv.Itoa(im.Ordinal)
				}
				key := im.DLL + "\x00" + fn
				r := rows[key]
				if r == nil {
					r = &row{dll: im.DLL, fn: fn, games: map[string]bool{}}
					rows[key] = r
				}
				r.games[rep.Game] = true
			}
		}
	}
	// summary.csv: one row per (dll, function).
	list := make([]*row, 0, len(rows))
	for _, r := range rows {
		list = append(list, r)
	}
	sort.Slice(list, func(i, j int) bool {
		gi, gj := len(list[i].games), len(list[j].games)
		if gi != gj {
			return gi > gj
		}
		if list[i].dll != list[j].dll {
			return list[i].dll < list[j].dll
		}
		return list[i].fn < list[j].fn
	})
	var b strings.Builder
	b.WriteString("dll,function,games\n")
	for _, r := range list {
		fmt.Fprintf(&b, "%s,%s,%d\n", r.dll, r.fn, len(r.games))
	}
	if err := os.WriteFile(filepath.Join(dir, "summary.csv"), []byte(b.String()), 0o644); err != nil {
		return err
	}
	// summary-dlls.csv: one row per system DLL.
	type dllRow struct {
		dll   string
		fns   map[string]bool
		games map[string]bool
	}
	dlls := map[string]*dllRow{}
	for _, r := range rows {
		d := dlls[r.dll]
		if d == nil {
			d = &dllRow{dll: r.dll, fns: map[string]bool{}, games: map[string]bool{}}
			dlls[r.dll] = d
		}
		d.fns[r.fn] = true
		for g := range r.games {
			d.games[g] = true
		}
	}
	dlist := make([]*dllRow, 0, len(dlls))
	for _, d := range dlls {
		dlist = append(dlist, d)
	}
	sort.Slice(dlist, func(i, j int) bool {
		if dlist[i].dll != dlist[j].dll {
			return dlist[i].dll < dlist[j].dll
		}
		return false
	})
	var db strings.Builder
	db.WriteString("dll,functions,games\n")
	for _, d := range dlist {
		fmt.Fprintf(&db, "%s,%d,%d\n", d.dll, len(d.fns), len(d.games))
	}
	if err := os.WriteFile(filepath.Join(dir, "summary-dlls.csv"), []byte(db.String()), 0o644); err != nil {
		return err
	}
	// summary-games.csv: one row per game; ne_only is 1 when the game has
	// 16-bit executables and no PE ones (needs a Win16 loader to run).
	sort.Slice(games, func(i, j int) bool { return games[i].game < games[j].game })
	var gb strings.Builder
	gb.WriteString("game,pe,ne,ne_only\n")
	for _, g := range games {
		only := 0
		if g.ne > 0 && g.pe == 0 {
			only = 1
		}
		fmt.Fprintf(&gb, "%s,%d,%d,%d\n", g.game, g.pe, g.ne, only)
	}
	return os.WriteFile(filepath.Join(dir, "summary-games.csv"), []byte(gb.String()), 0o644)
}

// parseTOML is a small line parser for the exact TOML format census writes.
func parseTOML(s string) (*Report, error) {
	rep := &Report{}
	var cur *FileReport
	lines := strings.Split(s, "\n")
	for i := 0; i < len(lines); i++ {
		line := strings.TrimSpace(lines[i])
		if line == "" || strings.HasPrefix(line, "#") {
			continue
		}
		if line == "[[exe]]" {
			rep.Files = append(rep.Files, FileReport{})
			cur = &rep.Files[len(rep.Files)-1]
			continue
		}
		if strings.HasPrefix(line, "imports") {
			rest := strings.TrimSpace(strings.TrimPrefix(line, "imports"))
			rest = strings.TrimSpace(strings.TrimPrefix(rest, "="))
			rest = strings.TrimSpace(strings.TrimPrefix(rest, "["))
			var parts []string
			for {
				if j := strings.Index(rest, "]"); j >= 0 {
					parts = append(parts, rest[:j])
					break
				}
				parts = append(parts, rest)
				i++
				if i >= len(lines) {
					return nil, errors.New("unterminated imports array")
				}
				rest = strings.TrimSpace(lines[i])
			}
			if cur == nil {
				return nil, errors.New("imports outside [[exe]]")
			}
			for _, entry := range strings.Split(strings.Join(parts, " "), "{") {
				entry = strings.TrimSpace(entry)
				if entry == "" {
					continue
				}
				if j := strings.Index(entry, "}"); j >= 0 {
					entry = entry[:j]
				}
				im, err := parseImportEntry(entry)
				if err != nil {
					return nil, err
				}
				cur.Imports = append(cur.Imports, im)
			}
			continue
		}
		eq := strings.Index(line, "=")
		if eq <= 0 {
			continue
		}
		key := strings.TrimSpace(line[:eq])
		val := strings.TrimSpace(line[eq+1:])
		switch key {
		case "game":
			rep.Game = unquote(val)
		case "path":
			if cur != nil {
				cur.Path = unquote(val)
			}
		case "format":
			if cur != nil {
				cur.Format = unquote(val)
			}
		}
	}
	return rep, nil
}

func parseImportEntry(inner string) (Import, error) {
	var im Import
	for _, part := range strings.Split(inner, ",") {
		eq := strings.Index(part, "=")
		if eq < 0 {
			continue
		}
		k := strings.TrimSpace(part[:eq])
		v := strings.TrimSpace(part[eq+1:])
		switch k {
		case "dll":
			im.DLL = unquote(v)
		case "name":
			im.Name = unquote(v)
		case "ordinal":
			n, err := strconv.Atoi(v)
			if err != nil {
				return im, err
			}
			im.Ordinal = n
			im.HasOrd = true
		case "delay":
			im.Delay = v == "true"
		}
	}
	return im, nil
}

func unquote(s string) string {
	s = strings.TrimSpace(s)
	if len(s) >= 2 && s[0] == '"' && s[len(s)-1] == '"' {
		return s[1 : len(s)-1]
	}
	return s
}
