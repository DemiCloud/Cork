// SPDX-License-Identifier: LGPL-2.1-or-later

package main

import (
	"fmt"
	"io/fs"
	"path/filepath"
	"strings"
)

// ok83 reports whether r is a legal 8.3 character: A-Z 0-9 and
// !#$%&'()-@^_`{}~ (case ignored). Spaces and everything else are illegal.
func ok83(r rune) bool {
	if r >= 'a' && r <= 'z' {
		r -= 'a' - 'A'
	}
	if r >= 'A' && r <= 'Z' {
		return true
	}
	if r >= '0' && r <= '9' {
		return true
	}
	switch r {
	case '!', '#', '$', '%', '&', '\'', '(', ')', '-', '@', '^', '_', '`', '{', '}', '~':
		return true
	}
	return false
}

// valid83 reports whether name is a valid 8.3 file name: base 1-8 chars,
// optional extension 1-3 chars, at most one dot, only 8.3 characters.
func valid83(name string) bool {
	if name == "" {
		return false
	}
	base, ext := name, ""
	if dot := strings.IndexByte(name, '.'); dot >= 0 {
		base = name[:dot]
		ext = name[dot+1:]
		if ext == "" {
			return false // trailing dot, no extension
		}
		if strings.IndexByte(ext, '.') >= 0 {
			return false // more than one dot
		}
	}
	if len(base) < 1 || len(base) > 8 {
		return false
	}
	if len(ext) > 3 {
		return false
	}
	for _, r := range base {
		if !ok83(r) {
			return false
		}
	}
	for _, r := range ext {
		if !ok83(r) {
			return false
		}
	}
	return true
}

// treeCensus is the result of walking a directory tree.
type treeCensus struct {
	Files     int
	LongNames int
	Examples  []string
}

// censusTree walks dir and counts files, plus files or directories whose
// name is not valid 8.3. Examples holds at most 10 relative paths of
// long names, in walk order.
func censusTree(dir string) (*treeCensus, error) {
	tc := &treeCensus{}
	err := filepath.WalkDir(dir, func(p string, d fs.DirEntry, err error) error {
		if err != nil {
			return err
		}
		if p == dir {
			return nil // skip the root itself
		}
		if d.Type().IsRegular() {
			tc.Files++
		}
		if !valid83(d.Name()) {
			tc.LongNames++
			if len(tc.Examples) < 10 {
				rel, err := filepath.Rel(dir, p)
				if err != nil {
					rel = p
				}
				tc.Examples = append(tc.Examples, filepath.ToSlash(rel))
			}
		}
		return nil
	})
	if err != nil {
		return nil, err
	}
	return tc, nil
}

// renderTreeKeys writes the files/long_names/long_name_examples keys.
func renderTreeKeys(b *strings.Builder, tc *treeCensus) {
	fmt.Fprintf(b, "files = %d\n", tc.Files)
	fmt.Fprintf(b, "long_names = %d\n", tc.LongNames)
	if len(tc.Examples) == 0 {
		b.WriteString("long_name_examples = []\n")
		return
	}
	b.WriteString("long_name_examples = [\n")
	for _, e := range tc.Examples {
		fmt.Fprintf(b, "  %q,\n", e)
	}
	b.WriteString("]\n")
}

// renderTree writes the tree census in the exact TOML format required.
func renderTree(game string, tc *treeCensus) string {
	var b strings.Builder
	fmt.Fprintf(&b, "game = %q\n\n", game)
	renderTreeKeys(&b, tc)
	return b.String()
}

// renderCombined writes one TOML with the tree census keys followed by the
// [[exe]] entries.
func renderCombined(game string, tc *treeCensus, files []FileReport) string {
	var b strings.Builder
	fmt.Fprintf(&b, "game = %q\n\n", game)
	renderTreeKeys(&b, tc)
	for _, f := range files {
		renderExe(&b, f)
	}
	return b.String()
}
