#!/usr/bin/env bash
# Bounded boot smoke test for the VECTORD x86-64 Multiboot2 bridge.
set -euo pipefail

iso_path="${1:-vectord-os64.iso}"
qemu_bin="${QEMU:-qemu-system-x86_64}"
timeout_seconds="${TIMEOUT_SECONDS:-12}"

if ! command -v "$qemu_bin" >/dev/null 2>&1; then
    echo "error: QEMU executable not found: $qemu_bin" >&2
    exit 2
fi
if ! command -v timeout >/dev/null 2>&1; then
    echo "error: GNU timeout is required" >&2
    exit 2
fi
if [[ ! -s "$iso_path" ]]; then
    echo "error: ISO is missing or empty: $iso_path" >&2
    exit 2
fi

log_file="$(mktemp)"
trap 'rm -f "$log_file"' EXIT

set +e
timeout --signal=TERM --kill-after=2s "${timeout_seconds}s" \
    "$qemu_bin" -machine pc -accel tcg -m 256M \
    -cdrom "$iso_path" -boot order=d -display none \
    -serial stdio -monitor none -no-reboot -no-shutdown \
    >"$log_file" 2>&1
qemu_status=$?
set -e

# A successful kernel intentionally remains in its console loop.
if [[ "$qemu_status" -ne 124 && "$qemu_status" -ne 137 ]]; then
    cat "$log_file"
    echo "error: QEMU exited unexpectedly (status $qemu_status)" >&2
    exit 1
fi

required_markers=(
    "=== VECTORD OS 64-bit Mode ==="
    "Boot magic: 0x0000000036D76289"
    "vectord64>"
)
for marker in "${required_markers[@]}"; do
    if ! grep -Fq "$marker" "$log_file"; then
        cat "$log_file"
        echo "error: missing boot marker: $marker" >&2
        exit 1
    fi
done

echo "PASS: x86-64 kernel entered long mode and received the Multiboot2 handoff."
