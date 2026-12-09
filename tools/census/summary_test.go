// SPDX-License-Identifier: LGPL-2.1-or-later

package main

import (
	"os"
	"path/filepath"
	"testing"
)

func TestSummarySkipsOwnDLL(t *testing.T) {
	dir := t.TempDir()
	writeTOML(t, dir, "antara.toml", `game = "antara"

[[exe]]
path = "ANTARA/MAIN.EXE"
format = "pe"
machine = "i386"
subsystem = "windows"
subsystem_version = "4.0"
threads = true
ddraw = false
dsound = false
imports = [
  { dll = "GAME.DLL", name = "SomeFunc" },
  { dll = "KERNEL32.DLL", name = "CreateThread" },
]

[[exe]]
path = "ANTARA/GAME.DLL"
format = "pe"
machine = "i386"
subsystem = "windows"
subsystem_version = "4.0"
threads = false
ddraw = false
dsound = false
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
	ddata, err := os.ReadFile(filepath.Join(dir, "summary-dlls.csv"))
	if err != nil {
		t.Fatal(err)
	}
	dwant := "dll,functions,games\n" +
		"KERNEL32.DLL,1,1\n"
	if string(ddata) != dwant {
		t.Errorf("summary-dlls.csv =\n%s\nwant:\n%s", ddata, dwant)
	}
}

func TestSummaryDllsCounts(t *testing.T) {
	dir := t.TempDir()
	writeTOML(t, dir, "alpha.toml", `game = "alpha"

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
  { dll = "KERNEL32.DLL", name = "GetTickCount" },
  { dll = "DDRAW.DLL", name = "DirectDrawCreate" },
]
`)
	writeTOML(t, dir, "beta.toml", `game = "beta"

[[exe]]
path = "b.exe"
format = "pe"
machine = "i386"
subsystem = "console"
subsystem_version = "4.0"
threads = false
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
		"KERNEL32.DLL,CreateThread,2\n" +
		"DDRAW.DLL,DirectDrawCreate,1\n" +
		"KERNEL32.DLL,GetTickCount,1\n"
	if string(data) != want {
		t.Errorf("summary.csv =\n%s\nwant:\n%s", data, want)
	}
	ddata, err := os.ReadFile(filepath.Join(dir, "summary-dlls.csv"))
	if err != nil {
		t.Fatal(err)
	}
	dwant := "dll,functions,games\n" +
		"DDRAW.DLL,1,1\n" +
		"KERNEL32.DLL,2,2\n"
	if string(ddata) != dwant {
		t.Errorf("summary-dlls.csv =\n%s\nwant:\n%s", ddata, dwant)
	}
}

func TestSummaryGamesNEOnly(t *testing.T) {
	dir := t.TempDir()
	writeTOML(t, dir, "a.toml", "game = \"a\"\n\n[[exe]]\npath = \"A.EXE\"\nformat = \"ne\"\n")
	writeTOML(t, dir, "b.toml", `game = "b"

[[exe]]
path = "B.EXE"
format = "pe"
machine = "i386"
subsystem = "windows"
subsystem_version = "4.0"
threads = false
ddraw = false
dsound = false
imports = []

[[exe]]
path = "BSETUP.EXE"
format = "ne"
`)
	if err := runSummary(dir); err != nil {
		t.Fatal(err)
	}
	data, err := os.ReadFile(filepath.Join(dir, "summary-games.csv"))
	if err != nil {
		t.Fatal(err)
	}
	want := "game,pe,ne,ne_only\na,0,1,1\nb,1,1,0\n"
	if string(data) != want {
		t.Errorf("summary-games.csv =\n%s\nwant:\n%s", data, want)
	}
}
