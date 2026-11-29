package runner

import (
	"bytes"
	"errors"
	"os"
	"path/filepath"
	"reflect"
	"strconv"
	"strings"
	"sync"
	"syscall"
	"testing"
	"time"
)

func TestSyncRunnerNormalSummaryAndProgress(t *testing.T) {
	r := NewSyncRunner()
	var mu sync.Mutex
	var gotProgress []float64
	var logBuf bytes.Buffer

	script := strings.Join([]string{
		"echo 'PROGRESS:25'",
		"echo 'Working...'",
		"echo 'PROGRESS:-5'",
		"echo 'PROGRESS:notanumber'",
		"echo 'PROGRESS:80'",
		"echo 'PROGRESS:150'",
		"echo 'SUMMARY: Scanned 2 | Matched 2 | Cached 2 | Badges 10 | Errors 0'",
	}, "; ")

	summary, err := r.Run("/bin/sh", []string{"-c", script}, func(p float64) {
		mu.Lock()
		gotProgress = append(gotProgress, p)
		mu.Unlock()
	}, &logBuf)
	if err != nil {
		t.Fatalf("unexpected error: %v", err)
	}
	if summary != "Scanned 2 | Matched 2 | Cached 2 | Badges 10 | Errors 0" {
		t.Fatalf("unexpected summary: %q", summary)
	}

	wantProgress := []float64{0.25, 0.0, 0.80, 1.0, 1.0}
	mu.Lock()
	gotCopy := append([]float64(nil), gotProgress...)
	mu.Unlock()
	if !reflect.DeepEqual(gotCopy, wantProgress) {
		t.Fatalf("progress sequence mismatch: got %v, want %v", gotCopy, wantProgress)
	}
	if !bytes.Contains(logBuf.Bytes(), []byte("Working...")) {
		t.Fatalf("expected non-progress log output, got %q", logBuf.String())
	}
	if bytes.Contains(logBuf.Bytes(), []byte("PROGRESS:")) {
		t.Fatalf("progress lines should not leak into log output, got %q", logBuf.String())
	}

	// Cancel after completion must be a safe no-op.
	r.Cancel()
}

func TestSyncRunnerFastExitNoDeadlock(t *testing.T) {
	r := NewSyncRunner()
	summary, err := r.Run("/bin/true", nil, nil, nil)
	if err != nil {
		t.Fatalf("unexpected error: %v", err)
	}
	if summary != "Sync complete" {
		t.Fatalf("expected fallback summary, got %q", summary)
	}
	<-r.Done()
}

func waitForPIDFile(t *testing.T, path string, timeout time.Duration) int {
	t.Helper()
	deadline := time.Now().Add(timeout)
	for time.Now().Before(deadline) {
		data, err := os.ReadFile(path)
		if err == nil {
			s := strings.TrimSpace(string(data))
			if pid, parseErr := strconv.Atoi(s); parseErr == nil && pid > 0 {
				return pid
			}
		}
		time.Sleep(10 * time.Millisecond)
	}
	t.Fatalf("timed out waiting for child PID file %s", path)
	return 0
}

func waitForProcessDead(pid int, timeout time.Duration) bool {
	deadline := time.Now().Add(timeout)
	for time.Now().Before(deadline) {
		if err := syscall.Kill(pid, 0); errors.Is(err, syscall.ESRCH) {
			return true
		}
		time.Sleep(10 * time.Millisecond)
	}
	return false
}

func TestSyncRunnerCancelKillsProcessGroup(t *testing.T) {
	tmpDir := t.TempDir()
	pidFile := filepath.Join(tmpDir, "grandchild.pid")
	tmpFile := pidFile + ".tmp"

	script := `sleep 30 & child=$!; printf '%d\n' "$child" > "$1"; mv "$1" "$2"; wait`

	r := NewSyncRunner()
	errCh := make(chan error, 1)
	go func() {
		_, err := r.Run("/bin/sh", []string{"-c", script, "_", tmpFile, pidFile}, nil, nil)
		errCh <- err
	}()

	childPID := waitForPIDFile(t, pidFile, 2*time.Second)
	if err := syscall.Kill(childPID, 0); err != nil {
		t.Fatalf("expected grandchild pid %d to be alive before Cancel(), got %v", childPID, err)
	}

	start := time.Now()
	r.Cancel()

	select {
	case <-r.Done():
	case <-time.After(3 * time.Second):
		_ = syscall.Kill(childPID, syscall.SIGKILL)
		t.Fatal("SyncRunner did not terminate after Cancel()")
	}

	err := <-errCh
	if !errors.Is(err, ErrCancelled) {
		t.Fatalf("expected ErrCancelled, got %v", err)
	}
	if elapsed := time.Since(start); elapsed > 2*time.Second {
		t.Fatalf("Cancel took too long: %v", elapsed)
	}
	if !waitForProcessDead(childPID, 1*time.Second) {
		_ = syscall.Kill(childPID, syscall.SIGKILL)
		t.Fatalf("grandchild pid %d survived Cancel() (process group was not killed)", childPID)
	}
}

func TestSyncRunnerCancelBeforeStart(t *testing.T) {
	r := NewSyncRunner()
	r.Cancel()

	_, err := r.Run("/bin/sleep", []string{"10"}, nil, nil)
	if !errors.Is(err, ErrCancelled) {
		t.Fatalf("expected ErrCancelled, got %v", err)
	}
	<-r.Done()
}

func TestSyncRunnerCancelRaceStress(t *testing.T) {
	const iterations = 25
	for i := 0; i < iterations; i++ {
		r := NewSyncRunner()
		errCh := make(chan error, 1)
		go func() {
			_, err := r.Run("/bin/sh", []string{"-c", "echo PROGRESS:10; sleep 5"}, func(float64) {}, nil)
			errCh <- err
		}()

		time.Sleep(time.Duration(i%5) * 5 * time.Millisecond)
		r.Cancel()

		select {
		case <-r.Done():
		case <-time.After(3 * time.Second):
			t.Fatalf("iteration %d: SyncRunner hung after Cancel()", i)
		}

		err := <-errCh
		if !errors.Is(err, ErrCancelled) {
			t.Fatalf("iteration %d: expected ErrCancelled, got %v", i, err)
		}
	}
}

func TestSyncRunnerFailureSurfacesLastLine(t *testing.T) {
	r := NewSyncRunner()
	_, err := r.Run("/bin/sh", []string{"-c", "echo 'first line'; echo 'RetroAchievements login failed' >&2; exit 1"}, nil, nil)
	if err == nil {
		t.Fatal("expected error, got nil")
	}
	if err.Error() != "RetroAchievements login failed" {
		t.Fatalf("unexpected error string: %q", err.Error())
	}
}

func TestSyncRunnerMissingBinaryError(t *testing.T) {
	r := NewSyncRunner()
	_, err := r.Run("/nonexistent/cheevoscraper-missing-bin", nil, nil, nil)
	if err == nil {
		t.Fatal("expected error for missing binary, got nil")
	}
	<-r.Done()
}
