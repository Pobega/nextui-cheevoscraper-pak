package runner

import (
	"bytes"
	"errors"
	"sync"
	"testing"
	"time"
)

func TestSyncRunnerNormalSummaryAndProgress(t *testing.T) {
	r := NewSyncRunner()
	var mu sync.Mutex
	var lastProgress float64
	var logBuf bytes.Buffer

	summary, err := r.Run("/bin/sh", []string{"-c", "echo 'PROGRESS:25'; echo 'Working...'; echo 'PROGRESS:80'; echo 'SUMMARY: Scanned 2 | Matched 2 | Cached 2 | Badges 10 | Errors 0'"}, func(p float64) {
		mu.Lock()
		lastProgress = p
		mu.Unlock()
	}, &logBuf)
	if err != nil {
		t.Fatalf("unexpected error: %v", err)
	}
	if summary != "Scanned 2 | Matched 2 | Cached 2 | Badges 10 | Errors 0" {
		t.Fatalf("unexpected summary: %q", summary)
	}
	mu.Lock()
	gotP := lastProgress
	mu.Unlock()
	if gotP != 1.0 {
		t.Fatalf("expected final progress 1.0, got %v", gotP)
	}
	if !bytes.Contains(logBuf.Bytes(), []byte("Working...")) {
		t.Fatalf("expected non-progress log output, got %q", logBuf.String())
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

func TestSyncRunnerCancelKillsProcessGroup(t *testing.T) {
	r := NewSyncRunner()
	errCh := make(chan error, 1)
	go func() {
		_, err := r.Run("/bin/sh", []string{"-c", "sleep 30 & wait"}, nil, nil)
		errCh <- err
	}()

	time.Sleep(100 * time.Millisecond)
	start := time.Now()
	r.Cancel()

	select {
	case <-r.Done():
	case <-time.After(3 * time.Second):
		t.Fatal("SyncRunner did not terminate after Cancel()")
	}

	err := <-errCh
	if !errors.Is(err, ErrCancelled) {
		t.Fatalf("expected ErrCancelled, got %v", err)
	}
	if elapsed := time.Since(start); elapsed > 2*time.Second {
		t.Fatalf("Cancel took too long: %v", elapsed)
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
