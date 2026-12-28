$ErrorActionPreference = 'Stop'

Describe 'local training upload boundary' {
    It 'uploads through sanitization and never stages factory assets' {
        $run = Get-Content (Join-Path $PSScriptRoot 'run.ps1') -Raw
        $files = Get-ChildItem $PSScriptRoot -File

        $run | Should -Match 'sanitize_dataset\.py'
        $run | Should -Match '--copy-sanitized'
        $run | Should -Match 'upload-batch'
        $run | Should -Not -Match 'Factory Library'
        $run | Should -Not -Match 'Equator2'
        $run | Should -Not -Match 'Soundpacks'
        $files.Name | Should -Not -Contain 'render-vm.ps1'
        $files.Name | Should -Not -Contain 'vm-render.ps1'
        $files.Name | Should -Not -Contain 'vm-prepare.ps1'
        $files.Name | Should -Not -Contain 'vm-parity.ps1'
    }

    It 'requires a local render map for new and reused datasets' {
        $run = Get-Content (Join-Path $PSScriptRoot 'run.ps1') -Raw
        $render = Get-Content (
            Join-Path $PSScriptRoot 'render-local.ps1'
        ) -Raw

        $run | Should -Match 'DatasetPrefix requires the local -LabelMap'
        $run | Should -Match 'local_label_map\.py'
        $run | Should -Match 'privacy\.json'
        $render | Should -Match 'local_label_map\.py.*snapshot'
        $render | Should -Match 'Invoke-Map ''record'''
        $render | Should -Match 'Invoke-Map ''validate-record'''
        $render | Should -Match 'run\.ps1'
        $render | Should -Match 'ValidateSet\(''pipeline\.py''\)'
    }

    It 'limits uploads to sanitized data and Python or JSON code' {
        $run = Get-Content (Join-Path $PSScriptRoot 'run.ps1') -Raw

        $run | Should -Match "allowed = '\.npz', '\.npy', '\.json', '\.jsonl'"
        $run | Should -Match "destination-path .*dataPrefix"
        $run | Should -Not -Match 'delete.*blob'
        $run | Should -Not -Match 'storage blob delete'
    }
}
