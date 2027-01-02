param(
    [string] $Base = "origin/main"
)

$ErrorActionPreference = "Stop"
$repo = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
Push-Location $repo
try {
    cmake -P tools/repo/test_cmake_architecture.cmake
    if ($LASTEXITCODE -ne 0) {
        throw "The CMake architecture tests failed."
    }

    python tools/schema/compile_schema.py --check `
        --schema preset-schema/2.0.11.document.json `
        --groups preset-schema/2.0.11.control-groups.json `
        --matrix docs/specs/CONTROL_MATRIX.md `
        --field-values preset-schema/2.0.11.field-values.json `
        --evidence test-data/equator2-2.0.11/evidence `
        --repo .
    if ($LASTEXITCODE -ne 0) {
        throw "The generated schema check failed."
    }

    python tools/schema/test_field_values.py
    if ($LASTEXITCODE -ne 0) {
        throw "The field value reference check failed."
    }

    python tools/schema/structural_fixtures.py --check `
        --evidence test-data/equator2-2.0.11/evidence `
        --repo .
    if ($LASTEXITCODE -ne 0) {
        throw "The structural fixture check failed."
    }

    python tools/schema/test_structural_fixtures.py
    if ($LASTEXITCODE -ne 0) {
        throw "The structural fixture tests failed."
    }

    python tools/schema/route_indexes.py --check --repo .
    if ($LASTEXITCODE -ne 0) {
        throw "The route index check failed."
    }

    python tools/schema/test_route_indexes.py
    if ($LASTEXITCODE -ne 0) {
        throw "The route index tests failed."
    }

    python tools/schema/parity_ledger.py --check
    if ($LASTEXITCODE -ne 0) {
        throw "The parity ledger check failed."
    }

    python tools/schema/test_parity_ledger.py
    if ($LASTEXITCODE -ne 0) {
        throw "The parity ledger tests failed."
    }

    python tools/differential/test_parity_report.py
    if ($LASTEXITCODE -ne 0) {
        throw "The parity report tests failed."
    }

    python tools/prism/test_deformer_runtime.py
    if ($LASTEXITCODE -ne 0) {
        throw "The DeFormer runtime pin tests failed."
    }

    python tools/prism/test_muscriptor_worker.py
    if ($LASTEXITCODE -ne 0) {
        throw "The MuScriptor worker tests failed."
    }

    python tools/test_preset_audit.py
    if ($LASTEXITCODE -ne 0) {
        throw "The preset audit tests failed."
    }

    python tools/repo/validate_assets.py
    if ($LASTEXITCODE -ne 0) {
        throw "The asset check failed."
    }

    python tools/repo/check_headless_tests.py
    if ($LASTEXITCODE -ne 0) {
        throw "The headless test check failed."
    }

    python tools/repo/test_check_changed_prose.py
    if ($LASTEXITCODE -ne 0) {
        throw "The prose range tests failed."
    }

    python tools/repo/check_changed_prose.py --base $Base --worktree
    if ($LASTEXITCODE -ne 0) {
        throw "The prose check failed."
    }
}
finally {
    Pop-Location
}
