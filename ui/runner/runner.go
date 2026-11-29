package runner

import (
	"bufio"
	"bytes"
	"errors"
	"fmt"
	"io"
	"os"
	"os/exec"
	"strconv"
	"strings"
	"sync"
	"syscall"
)

// ErrCancelled is returned when Run is aborted via Cancel.
var ErrCancelled = errors.New("sync cancelled")

// SyncRunner executes a subprocess in its own process group, streams
// PROGRESS:<0-100> lines from stdout/stderr via onProgress, and allows safe
// cancellation from another goroutine without concurrent cmd.Wait() races.
type SyncRunner struct {
	mu              sync.Mutex
	pid             int
	exited          bool
	cancelRequested bool
	done            chan struct{}
}

func NewSyncRunner() *SyncRunner {
	return &SyncRunner{
		done: make(chan struct{}),
	}
}

// Done is closed once Run finishes and the child process has been reaped.
func (r *SyncRunner) Done() <-chan struct{} {
	return r.done
}

// Cancel terminates the running child process group (if still alive) and
// prevents a not-yet-started child from launching. Safe to call concurrently
// or after exit.
func (r *SyncRunner) Cancel() {
	r.mu.Lock()
	r.cancelRequested = true
	targetPid := r.pid
	stillRunning := targetPid > 0 && !r.exited
	r.mu.Unlock()

	if stillRunning {
		_ = syscall.Kill(-targetPid, syscall.SIGKILL)
	}
}

// Run executes bin with args, reporting progress [0.0, 1.0] via onProgress,
// writing non-progress output to logOut (if non-nil), and returning the
// SUMMARY line (or fallback text) on success.
func (r *SyncRunner) Run(bin string, args []string, onProgress func(float64), logOut io.Writer) (string, error) {
	defer close(r.done)

	pr, pw, err := os.Pipe()
	if err != nil {
		return "", err
	}

	cmd := exec.Command(bin, args...)
	cmd.SysProcAttr = &syscall.SysProcAttr{Setpgid: true}
	cmd.Stdout = pw
	cmd.Stderr = pw

	r.mu.Lock()
	if r.cancelRequested {
		r.mu.Unlock()
		_ = pr.Close()
		_ = pw.Close()
		return "", ErrCancelled
	}
	if startErr := cmd.Start(); startErr != nil {
		r.mu.Unlock()
		_ = pr.Close()
		_ = pw.Close()
		return "", startErr
	}
	r.pid = cmd.Process.Pid
	r.mu.Unlock()

	// Close parent's write end so scanner finishes cleanly on child exit.
	_ = pw.Close()

	var outBuf bytes.Buffer
	scanner := bufio.NewScanner(pr)
	scanner.Buffer(make([]byte, 0, 64*1024), 1024*1024)
	for scanner.Scan() {
		line := scanner.Text()
		if strings.HasPrefix(line, "PROGRESS:") {
			if pct, convErr := strconv.Atoi(strings.TrimSpace(strings.TrimPrefix(line, "PROGRESS:"))); convErr == nil {
				if pct < 0 {
					pct = 0
				} else if pct > 100 {
					pct = 100
				}
				if onProgress != nil {
					onProgress(float64(pct) / 100.0)
				}
			}
			continue
		}
		outBuf.WriteString(line)
		outBuf.WriteByte('\n')
	}
	_ = pr.Close()

	waitErr := cmd.Wait()

	r.mu.Lock()
	r.exited = true
	wasCancelled := r.cancelRequested
	r.mu.Unlock()

	output := outBuf.String()
	if logOut != nil && output != "" {
		_, _ = fmt.Fprint(logOut, output)
	}

	if wasCancelled {
		return "", ErrCancelled
	}

	if onProgress != nil {
		onProgress(1.0)
	}

	for _, line := range strings.Split(output, "\n") {
		if strings.HasPrefix(line, "SUMMARY:") {
			return strings.TrimSpace(strings.TrimPrefix(line, "SUMMARY:")), nil
		}
	}

	if waitErr != nil {
		lastLine := ""
		for _, line := range strings.Split(strings.TrimSpace(output), "\n") {
			if t := strings.TrimSpace(line); t != "" {
				lastLine = t
			}
		}
		if lastLine != "" {
			return "", fmt.Errorf("%s", lastLine)
		}
		return "", fmt.Errorf("sync failed: %v", waitErr)
	}

	return "Sync complete", nil
}
