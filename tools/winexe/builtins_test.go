package main

import (
	"archive/tar"
	"bytes"
	"context"
	"crypto/md5"
	"fmt"
	"os"
	"path/filepath"
	"strings"
	"testing"
	"time"
)

// Text from the builtins ends lines with \n alone on every system: the script compares $(...) results with numbers and
// names, and a \r left by a Windows-style line end made "114\r" differ from "114" (issue #76: goawk writes \r\n on Windows
// unless told not to).
func TestBuiltinsWriteUnixNewlines(t *testing.T) {
	ls := "-rwxr-xr-x  1 0  0  114 Dec 13 11:56 /bin/start_screen.sh\n"
	cases := []struct {
		name string
		args []string
		in   string
		want string
	}{
		{"awk", []string{"{print $5}"}, ls, "114\n"},
		{"awk", []string{"-F", ":", "{print $2; print $1}"}, "a:b\n", "b\na\n"},
		{"sed", []string{"s/114/115/"}, ls, strings.Replace(ls, "114", "115", 1)},
		{"grep", []string{"start"}, ls, ls},
		{"tr", []string{"-s", " "}, "a  b\n", "a b\n"},
	}
	for _, tc := range cases {
		var out, errb bytes.Buffer
		c := &cmdIO{ctx: context.Background(), in: strings.NewReader(tc.in), out: &out, err: &errb, dir: t.TempDir(),
			getenv: os.Getenv}
		if rc := builtins[tc.name](c, tc.args); rc != 0 {
			t.Fatalf("%s %q: status %d, %s", tc.name, tc.args, rc, errb.String())
		}
		if out.String() != tc.want {
			t.Errorf("%s %q: got %q, want %q", tc.name, tc.args, out.String(), tc.want)
		}
	}
}

// what carplay-advanced-entrynav2.sh asks of the computer's tools: md5sum (the Entry Evo unit's busybox has it, sha256sum
// it has not) and tar -tf (the names in a backup the head unit made)
func TestMd5sumAndTarList(t *testing.T) {
	dir := t.TempDir()
	content := []byte("a library\n")
	f := filepath.Join(dir, "lib.so")
	if err := os.WriteFile(f, content, 0o755); err != nil {
		t.Fatal(err)
	}
	sum := md5.Sum(content)
	run := func(name string, in string, args ...string) string {
		var out, errb bytes.Buffer
		c := &cmdIO{ctx: context.Background(), in: strings.NewReader(in), out: &out, err: &errb, dir: dir, getenv: os.Getenv}
		if rc := builtins[name](c, args); rc != 0 {
			t.Fatalf("%s %q: status %d, %s", name, args, rc, errb.String())
		}
		return out.String()
	}
	want := fmt.Sprintf("%x  %s\n", sum, f) // the name as given
	if got := run("md5sum", "", f); got != want {
		t.Errorf("md5sum file: %q, want %q", got, want)
	}
	if got := run("md5sum", string(content), "-"); got != fmt.Sprintf("%x  -\n", sum) {
		t.Errorf("md5sum stdin: %q", got)
	}

	arc := filepath.Join(dir, "backup.tar")
	name0, name1 := "opt/app/cisu/carplay-advanced/", "opt/app/cisu/carplay-advanced/version"
	w, err := os.Create(arc)
	if err != nil {
		t.Fatal(err)
	}
	tw := tar.NewWriter(w)
	hdr := &tar.Header{Typeflag: tar.TypeDir, Name: name0, Mode: 0o755, Uname: "root", Gname: "root"}
	if err := tw.WriteHeader(hdr); err != nil {
		t.Fatal(err)
	}
	hdr = &tar.Header{Typeflag: tar.TypeReg, Name: name1, Mode: 0o644, Size: int64(len(content)), Uname: "root", Gname: "root",
		ModTime: time.Date(2026, 12, 25, 1, 2, 3, 0, time.UTC)}
	if err := tw.WriteHeader(hdr); err != nil {
		t.Fatal(err)
	}
	tw.Write(content)
	tw.Close()
	w.Close()
	if got := run("tar", "", "-tf", arc); got != name0+"\n"+name1+"\n" {
		t.Errorf("tar -tf: %q", got)
	}
	verbose := run("tar", "", "-tvf", arc)
	for _, want := range []string{"drwxr-xr-x root/root", "-rw-r--r-- root/root", " " + fmt.Sprint(len(content)) + " " + hdr.ModTime.Local().Format("2006-01-02 15:04") + " " + name1 + "\n"} {
		if !strings.Contains(verbose, want) {
			t.Errorf("tar -tvf: %q lacks %q", verbose, want)
		}
	}
	if c := (&cmdIO{ctx: context.Background(), in: strings.NewReader(""), out: &bytes.Buffer{}, err: &bytes.Buffer{}, dir: dir}); bTar(c, []string{"-xf", arc}) == 0 {
		t.Errorf("tar -xf: extracting is not the computer's part, it must say so")
	}
}
