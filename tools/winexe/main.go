// carplay-advanced.exe: runs carplay-advanced.sh (next to the exe) on a computer without a POSIX shell (Windows), with its own
// shell interpreter (mvdan.cc/sh), its own SSH client (golang.org/x/crypto/ssh: one connection per run, as the script's
// ControlMaster) and the few tools the script calls (builtins.go). Nothing else is needed on the computer.
package main

import (
	"context"
	"fmt"
	"os"
	"path/filepath"
	"strings"

	"mvdan.cc/sh/v3/expand"
	"mvdan.cc/sh/v3/interp"
	"mvdan.cc/sh/v3/syntax"
)

// The installer script this program runs, next to the exe: carplay-advanced.sh (NBT Evo). The Entry Evo build of the same
// program, carplay-advanced-entrynav2.exe, is linked with -ldflags "-X main.scriptName=carplay-advanced-entrynav2.sh"
// (tools/winexe/build.sh): the same interpreter, tools and ssh, its own script. CPA_SCRIPT names any other script.
var scriptName = "carplay-advanced.sh"

// the program's own name, for its messages (carplay-advanced.exe, carplay-advanced-entrynav2.exe)
func prog() string {
	if len(os.Args) > 0 && os.Args[0] != "" {
		return filepath.Base(os.Args[0])
	}
	return "carplay-advanced.exe"
}

func fatal(format string, a ...any) {
	fmt.Fprintf(os.Stderr, prog()+": "+format+"\n", a...)
	pause()
	os.Exit(1)
}

// findScript: the script next to the exe (the release folder: plugin/ is there too), else in the current folder
func findScript() string {
	if s := os.Getenv("CPA_SCRIPT"); s != "" {
		return s
	}
	var tries []string
	if exe, err := os.Executable(); err == nil {
		if r, err := filepath.EvalSymlinks(exe); err == nil {
			exe = r
		}
		tries = append(tries, filepath.Join(filepath.Dir(exe), scriptName))
	}
	if wd, err := os.Getwd(); err == nil {
		tries = append(tries, filepath.Join(wd, scriptName))
	}
	for _, t := range tries {
		if st, err := os.Stat(t); err == nil && st.Mode().IsRegular() {
			return t
		}
	}
	fatal("%s not found next to the program (%s). Keep %s in the release folder, next to %s and plugin/.",
		scriptName, strings.Join(tries, ", "), prog(), scriptName)
	return ""
}

func main() {
	setupConsole()
	script := filepath.ToSlash(findScript())
	src, err := os.ReadFile(script)
	if err != nil {
		fatal("cannot read %s: %v", script, err)
	}
	file, err := syntax.NewParser(syntax.Variant(syntax.LangBash)).Parse(strings.NewReader(string(src)), script)
	if err != nil {
		fatal("%s does not parse: %v", script, err)
	}
	args := os.Args[1:]
	if len(args) == 0 && doubleClicked() {
		args = askAction()
	}
	env := os.Environ()
	env = append(env, "CPA_EXE=1")
	if os.Getenv("HOME") == "" {
		if h, err := os.UserHomeDir(); err == nil {
			env = append(env, "HOME="+filepath.ToSlash(h))
		}
	}
	r, err := interp.New(
		interp.StdIO(os.Stdin, os.Stdout, os.Stderr),
		interp.Env(expand.ListEnviron(env...)),
		interp.Params(append([]string{"--"}, args...)...),
		interp.ExecHandlers(execMiddleware),
		interp.OpenHandler(openHandler),
		interp.CallHandler(callHandler),
	)
	if err != nil {
		fatal("%v", err)
	}
	ctx := context.Background()
	err = r.Run(ctx, file)
	closeAllSSH()
	code := 0
	if st, ok := interp.IsExitStatus(err); ok {
		code = int(st)
	} else if err != nil {
		fmt.Fprintln(os.Stderr, err)
		code = 1
	}
	if doubleClicked() {
		pause()
	}
	os.Exit(code)
}
