// SPDX-License-Identifier: LGPL-2.1-or-later

package main

import "testing"

func TestWithInstaller(t *testing.T) {
	in := "game = \"X\"\n\n[[exe]]\npath = \"A.EXE\"\n"
	want := "game = \"X\"\ninstaller = \"cab\"\n\n[[exe]]\npath = \"A.EXE\"\n"
	if got := withInstaller(in, "cab"); got != want {
		t.Errorf("got %q", got)
	}
	if got := withInstaller(in, ""); got != in {
		t.Errorf("empty changed text: %q", got)
	}
	if got := withInstaller("game = \"X\"\n", "inno"); got != "game = \"X\"\ninstaller = \"inno\"\n" {
		t.Errorf("game-only: %q", got)
	}
}

func TestValidInstaller(t *testing.T) {
	if !validInstaller("installshield") || validInstaller("nsis2") || validInstaller("") {
		t.Error("validInstaller wrong")
	}
}
