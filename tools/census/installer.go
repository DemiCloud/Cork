// SPDX-License-Identifier: LGPL-2.1-or-later

package main

import (
	"fmt"
	"strings"
)

// installerKinds are the allowed values of the installer key: how the game
// is put on disk. "none" means no installer (files copied or run from disc).
var installerKinds = []string{
	"none", "own", "cab", "installshield", "is3", "inno", "wise", "other",
}

func validInstaller(s string) bool {
	for _, k := range installerKinds {
		if s == k {
			return true
		}
	}
	return false
}

// withInstaller inserts an installer key right after the leading game line.
// An empty installer leaves text unchanged.
func withInstaller(text, installer string) string {
	if installer == "" {
		return text
	}
	line, rest, _ := strings.Cut(text, "\n")
	return line + "\n" + fmt.Sprintf("installer = %q\n", installer) + rest
}
