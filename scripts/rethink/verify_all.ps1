# SPDX-License-Identifier: GPL-3.0-or-later
# One-command full PC verification suite for the DDD Core-First Deluge fork.
# Runs every deterministic check, host/sanitizer/ARM/bare-metal/QEMU test, and builds + audits
# the Shift-bootable RZ/A1L OLED firmware image (build-oled/deluge-ddd-oled.bin).

param(
    [switch]$SkipDocker
)

$ErrorActionPreference = "Stop"
$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$DockerMountPath = $RepoRoot -replace '\\', '/'
$Results = @()
$AnyFailed = $false

function Invoke-Gate {
    param(
        [string]$Name,
        [scriptblock]$Action
    )
    Write-Host "`n============================================================" -ForegroundColor Cyan
    Write-Host "GATE: $Name" -ForegroundColor Cyan
    Write-Host "============================================================" -ForegroundColor Cyan
    $sw = [System.Diagnostics.Stopwatch]::StartNew()
    try {
        & $Action
        if ($LASTEXITCODE -ne 0) {
            throw "Command exited with code $LASTEXITCODE"
        }
        $sw.Stop()
        $script:Results += [PSCustomObject]@{ Gate = $Name; Status = "PASS"; Seconds = [Math]::Round($sw.Elapsed.TotalSeconds, 1) }
        Write-Host "[PASS] $Name ($($sw.Elapsed.TotalSeconds.ToString('F1'))s)" -ForegroundColor Green
    } catch {
        $sw.Stop()
        $script:AnyFailed = $true
        $script:Results += [PSCustomObject]@{ Gate = $Name; Status = "FAIL"; Seconds = [Math]::Round($sw.Elapsed.TotalSeconds, 1) }
        Write-Host "[FAIL] $Name : $_" -ForegroundColor Red
    }
}

Push-Location $RepoRoot
try {
    Invoke-Gate "Plan Integrity (check_plan.py)" {
        python scripts/rethink/check_plan.py
    }

    Invoke-Gate "DDD Boundary & Modularity Hygiene (<=75L/fn, <=600L/file, <=7p)" {
        python scripts/rethink/check_code_hygiene.py
    }

    Invoke-Gate "Python Tooling & Simulator Unit Tests" {
        python -m unittest discover -s scripts/rethink -p "test_*.py"
    }

    if (-not $SkipDocker) {
        Invoke-Gate "Host 64-bit + 32-bit + ASan/UBSan/LSan (check_host.sh)" {
            docker run --rm -v "${DockerMountPath}:/workspace:ro" deluge-rethink:local `
                bash -c "sed 's/\r$//' /workspace/scripts/rethink/check_host.sh | bash -s /workspace"
        }

        Invoke-Gate "ARMv7-A Cross-Compile + qemu-arm (check_arm.sh)" {
            docker run --rm -v "${DockerMountPath}:/workspace:ro" deluge-rethink-arm:local `
                bash -c "sed 's/\r$//' /workspace/scripts/rethink/check_arm.sh | bash -s /workspace"
        }

        Invoke-Gate "Bare-Metal RZ/A1L ELF + 0 B .data/.bss Audit (check_baremetal.sh)" {
            docker run --rm -v "${DockerMountPath}:/workspace:ro" deluge-rethink-baremetal:local `
                bash -c "sed 's/\r$//' /workspace/scripts/rethink/check_baremetal.sh | bash -s /workspace"
        }

        Invoke-Gate "Zero-OS Bare-Metal Cortex-A9 QEMU Execution (check_qemu_baremetal.sh)" {
            docker run --rm -v "${DockerMountPath}:/workspace:ro" deluge-rethink-baremetal:local `
                bash -c "sed 's/\r$//' /workspace/scripts/rethink/check_qemu_baremetal.sh | bash -s /workspace"
        }

        Invoke-Gate "Shift-Bootable RZ/A1L OLED .bin Build & Header Audit" {
            docker run --rm -v "${DockerMountPath}:/workspace:rw" deluge-rethink-baremetal:local `
                bash -c "sed 's/\r$//' /workspace/scripts/rethink/build_deluge_oled_bin.sh | bash -s /workspace /workspace/build-oled"
        }
    }

    Write-Host "`n==================== VERIFICATION SUMMARY ====================" -ForegroundColor Cyan
    $Results | Format-Table -AutoSize
    if ($AnyFailed) {
        Write-Host "OVERALL: FAILED" -ForegroundColor Red
        exit 1
    }
    Write-Host "OVERALL: ALL PC GATES PASSED (physical Deluge Shift-boot remains hardware-unverified)" -ForegroundColor Green
    exit 0
} finally {
    Pop-Location
}
