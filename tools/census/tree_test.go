// SPDX-License-Identifier: LGPL-2.1-or-later

package main

import (
	"os"
	"path/filepath"
	"testing"
)

func TestValid83(t *testing.T) {
	cases := []struct {
		name string
		want bool
	}{
		{"A.EXE", true},
		{"a.exe", true},
		{"ABCDEFGH.EX", true},
		{"A", true},
		{"!#$%&'()", true},
		{"A-B.EXE", true},
		{"A_B.EXE", true},
		{"A.B.C", false},
		{".HIDDEN", false},
		{"A.", false},
		{"ABCDEFGHI.EXE", false},
		{"A.EXEX", false},
		{"A B.EXE", false},
		{"A.B.EXE", false},
		{"Ä.EXE", false},
		{"", false},
	}
	for _, c := range cases {
		if got := valid83(c.name); got != c.want {
			t.Errorf("valid83(%q) = %v, want %v", c.name, got, c.want)
		}
	}
}

func TestCensusTree(t *testing.T) {
	dir := t.TempDir()
	// Valid 8.3 names.
	mustWrite(t, filepath.Join(dir, "A.EXE"), "x")
	mustMkdir(t, filepath.Join(dir, "DATA"))
	mustWrite(t, filepath.Join(dir, "DATA", "MAP1.BIN"), "x")
	// Long names: a file and a directory, plus one nested.
	mustWrite(t, filepath.Join(dir, "very long file name.txt"), "x")
	mustMkdir(t, filepath.Join(dir, "level one dir"))
	mustWrite(t, filepath.Join(dir, "level one dir", "another long name.dat"), "x")

	tc, err := censusTree(dir)
	if err != nil {
		t.Fatal(err)
	}
	if tc.Files != 4 {
		t.Errorf("files = %d, want 4", tc.Files)
	}
	if tc.LongNames != 3 {
		t.Errorf("long_names = %d, want 3", tc.LongNames)
	}
	want := []string{
		"level one dir",
		"level one dir/another long name.dat",
		"very long file name.txt",
	}
	if len(tc.Examples) != len(want) {
		t.Fatalf("examples = %v, want %v", tc.Examples, want)
	}
	for i := range want {
		if tc.Examples[i] != want[i] {
			t.Errorf("examples[%d] = %q, want %q", i, tc.Examples[i], want[i])
		}
	}
}

func TestTreeExamplesCapped(t *testing.T) {
	dir := t.TempDir()
	for i := 0; i < 12; i++ {
		name := filepath.Join(dir, "long name file "+string(rune('a'+i))+".txt")
		mustWrite(t, name, "x")
	}
	tc, err := censusTree(dir)
	if err != nil {
		t.Fatal(err)
	}
	if tc.LongNames != 12 {
		t.Errorf("long_names = %d, want 12", tc.LongNames)
	}
	if len(tc.Examples) != 10 {
		t.Errorf("len(examples) = %d, want 10", len(tc.Examples))
	}
}

func TestRenderTree(t *testing.T) {
	tc := &treeCensus{
		Files:     4,
		LongNames: 3,
		Examples:  []string{"level one dir", "level one dir/another long name.dat", "very long file name.txt"},
	}
	got := renderTree("NAME", tc)
	want := `game = "NAME"

files = 4
long_names = 3
long_name_examples = [
  "level one dir",
  "level one dir/another long name.dat",
  "very long file name.txt",
]
`
	if got != want {
		t.Errorf("render mismatch:\n--- got ---\n%s--- want ---\n%s", got, want)
	}
}

func TestRenderTreeNoLongNames(t *testing.T) {
	tc := &treeCensus{Files: 2, LongNames: 0}
	got := renderTree("NAME", tc)
	want := `game = "NAME"

files = 2
long_names = 0
long_name_examples = []
`
	if got != want {
		t.Errorf("render mismatch:\n--- got ---\n%s--- want ---\n%s", got, want)
	}
}

// TestSummaryIgnoresTreeTOML checks that the summary command still works
// when the directory also contains a tree census TOML (summary unchanged).
func TestSummaryIgnoresTreeTOML(t *testing.T) {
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
]
`)
	writeTOML(t, dir, "tree.toml", `game = "tree"

files = 4
long_names = 3
long_name_examples = [
  "level one dir",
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

func mustWrite(t *testing.T, path, content string) {
	t.Helper()
	if err := os.WriteFile(path, []byte(content), 0o644); err != nil {
		t.Fatal(err)
	}
}

func mustMkdir(t *testing.T, path string) {
	t.Helper()
	if err := os.MkdirAll(path, 0o755); err != nil {
		t.Fatal(err)
	}
}
