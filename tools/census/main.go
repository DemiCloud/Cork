// SPDX-License-Identifier: LGPL-2.1-or-later

package main

import (
	"flag"
	"fmt"
	"os"
	"path/filepath"
	"strings"
)

func main() {
	if len(os.Args) >= 2 && os.Args[1] == "summary" {
		if len(os.Args) != 3 {
			fmt.Fprintln(os.Stderr, "usage: census summary DIR")
			os.Exit(2)
		}
		if err := runSummary(os.Args[2]); err != nil {
			fmt.Fprintln(os.Stderr, "census:", err)
			os.Exit(1)
		}
		return
	}

	fs := flag.NewFlagSet("census", flag.ExitOnError)
	game := fs.String("game", "", "game name")
	out := fs.String("o", "", "output directory (writes DIR/NAME.toml)")
	tree := fs.String("tree", "", "walk DIR and count non-8.3 file names")
	installer := fs.String("installer", "", "installer family: "+strings.Join(installerKinds, "|"))
	if err := fs.Parse(os.Args[1:]); err != nil {
		os.Exit(2)
	}

	files := fs.Args()
	if *installer != "" && !validInstaller(*installer) {
		fmt.Fprintf(os.Stderr, "census: -installer must be one of %s\n", strings.Join(installerKinds, ", "))
		os.Exit(2)
	}

	var text string
	if *tree == "" && len(files) == 0 && *installer != "" && *game != "" {
		text = fmt.Sprintf("game = %q\n", *game)
	} else if *tree != "" {
		if *game == "" {
			*game = strings.TrimSuffix(filepath.Base(*tree), filepath.Ext(*tree))
		}
		tc, err := censusTree(*tree)
		if err != nil {
			fmt.Fprintln(os.Stderr, "census:", err)
			os.Exit(1)
		}
		if len(files) == 0 {
			text = renderTree(*game, tc)
		} else {
			rep, err := buildReport(*game, files)
			if err != nil {
				fmt.Fprintln(os.Stderr, "census:", err)
				os.Exit(1)
			}
			relPaths(rep.Files, *tree)
			text = renderCombined(*game, tc, rep.Files)
		}
	} else {
		if len(files) == 0 {
			fmt.Fprintln(os.Stderr, "usage: census [-game NAME] [-o DIR] FILE...")
			os.Exit(2)
		}
		if *game == "" {
			*game = strings.TrimSuffix(filepath.Base(files[0]), filepath.Ext(files[0]))
		}
		rep, err := buildReport(*game, files)
		if err != nil {
			fmt.Fprintln(os.Stderr, "census:", err)
			os.Exit(1)
		}
		relPaths(rep.Files, "")
		text = render(rep)
	}

	text = withInstaller(text, *installer)

	if *out == "" {
		fmt.Print(text)
		return
	}
	if err := os.MkdirAll(*out, 0o755); err != nil {
		fmt.Fprintln(os.Stderr, "census:", err)
		os.Exit(1)
	}
	p := filepath.Join(*out, *game+".toml")
	if err := os.WriteFile(p, []byte(text), 0o644); err != nil {
		fmt.Fprintln(os.Stderr, "census:", err)
		os.Exit(1)
	}
}

// relPaths makes recorded paths safe to commit: relative to root (with
// forward slashes) when the file is under it, otherwise the base name.
func relPaths(fs []FileReport, root string) {
	for i := range fs {
		p := fs[i].Path
		if root != "" {
			if r, err := filepath.Rel(root, p); err == nil && !strings.HasPrefix(r, "..") {
				fs[i].Path = filepath.ToSlash(r)
				continue
			}
		}
		fs[i].Path = filepath.Base(p)
	}
}
