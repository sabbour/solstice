$ErrorActionPreference = 'Stop'

Describe 'resource group probe' {
    It 'uses a successful command for the missing resource group state' {
        $source = Get-Content (Join-Path $PSScriptRoot 'setup.ps1') -Raw

        $source | Should -Match 'az group exists -n \$ResourceGroup'
        $source | Should -Not -Match 'az group show -n \$ResourceGroup'
    }
}

Describe 'Invoke-Shards' {
    BeforeAll {
        $source = Get-Content (Join-Path $PSScriptRoot 'vm-render.ps1') -Raw
        $ast = [System.Management.Automation.Language.Parser]::ParseInput(
            $source, [ref]$null, [ref]$null)
        $task = $ast.FindAll({
            param($node)
            $node -is [System.Management.Automation.Language.StringConstantExpressionAst] -and
                $node.Value.StartsWith('$root = ''C:\prism''')
        }, $true)[0].Value
        $start = $task.IndexOf('function Invoke-Shards')
        $end = $task.IndexOf("`r`n`r`n`$generate =", $start)
        Invoke-Expression $task.Substring($start, $end - $start)

        $script:config = @{ start = 7; end = 8; processes = 1 }
        $script:root = 'C:\prism'
        $script:python = 'python.exe'
        function Write-Log {}
        function Send-Train {}
    }

    It 'throws after four attempts when a shard never produces output' {
        Mock Write-Log {}
        Mock Test-Path { $false }
        Mock Start-Sleep {}
        Mock Get-Date { [datetime]::new(2026, 1, 1) }
        Mock Start-Process {
            [pscustomobject]@{ HasExited = $true }
        }
        Mock Send-Train {}

        { Invoke-Shards 'render' @('worker.py') 'C:\missing' 1 0 } |
            Should -Throw 'render failed for shards 7 after four attempts'
        Should -Invoke Start-Process -Times 4 -Exactly
        Should -Invoke Send-Train -Times 0 -Exactly
    }
}

Describe 'final upload' {
    BeforeAll {
        $source = Get-Content (Join-Path $PSScriptRoot 'vm-render.ps1') -Raw
        $ast = [System.Management.Automation.Language.Parser]::ParseInput(
            $source, [ref]$null, [ref]$null)
        $task = $ast.FindAll({
            param($node)
            $node -is [System.Management.Automation.Language.StringConstantExpressionAst] -and
                $node.Value.StartsWith('$root = ''C:\prism''')
        }, $true)[0].Value
        $taskAst = [System.Management.Automation.Language.Parser]::ParseInput(
            $task, [ref]$null, [ref]$null)
        foreach ($name in 'Invoke-AzCopy', 'Copy-Out') {
            $function = $taskAst.Find({
                param($node)
                $node -is [System.Management.Automation.Language.FunctionDefinitionAst] -and
                    $node.Name -eq $name
            }, $true)
            Invoke-Expression $function.Extent.Text
        }
        function Write-Log {}
    }

    It 'throws when a required upload fails' {
        Mock Write-Log {}
        Mock Invoke-AzCopy { 1 }

        { Copy-Out 'source' 'target' '*.npz' -Required } |
            Should -Throw 'upload failed: source'
        Should -Invoke Write-Log -Times 1 -Exactly
    }

    It 'keeps a periodic upload failure nonfatal' {
        Mock Write-Log {}
        Mock Invoke-AzCopy { 1 }

        { Copy-Out 'source' 'target' '*.npz' } | Should -Not -Throw
        Should -Invoke Write-Log -Times 1 -Exactly
    }

    It 'uploads fine folders to the training account' {
        $source = Get-Content (Join-Path $PSScriptRoot 'vm-render.ps1') -Raw

        $source | Should -Match '\$root\\transfer\\factory-data\\\*'
        $source | Should -Match '\$root\\transfer\\factory-separated\\\*'
        $source | Should -Not -Match 'Copy-Out "\$root\\raw'
        $source | Should -Not -Match 'Copy-Out "\$root\\out\\\*" "\$\(\$config\.train\)'
    }

    It 'checks the rendered and separated folder layout with fine mode' {
        $pipeline = Get-Content (Join-Path $PSScriptRoot 'pipeline.py') -Raw
        $pipeline | Should -Match 'choices=\("fine",\)'
        $pipeline | Should -Match 'optional_directory\(args\.data, "factory-separated"\)'
        $pipeline | Should -Not -Match 'require_directory'
    }

    It 'sanitizes direct uploads and verifies reused dataset prefixes' {
        $run = Get-Content (Join-Path $PSScriptRoot 'run.ps1') -Raw

        $run | Should -Match 'sanitize_dataset\.py'
        $run | Should -Match 'privacy\.json'
        $run | Should -Match 'DatasetPrefix requires the local -LabelMap'
        $run | Should -Not -Match 'upload-batch.*-s \$DataFolder'
        $run | Should -Match 'factory-data\\privacy\.json'
        $run | Should -Match '\$uploadSource = \$DataFolder'
    }

    It 'preserves a validated Stage map and binds each render' {
        $render = Get-Content (Join-Path $PSScriptRoot 'render-vm.ps1') -Raw
        $vm = Get-Content (Join-Path $PSScriptRoot 'vm-render.ps1') -Raw
        $sanitize = Get-Content (Join-Path $PSScriptRoot 'sanitize_dataset.py') -Raw

        $render | Should -Match 'if \(\$CodeOnly\)'
        $render | Should -Match 'validate --map \$labelMap'
        $render | Should -Match 'Get-OptionValues.*--preset-root'
        $render | Should -Match 'Binding = \$binding'
        $sanitize | Should -Match 'dataset_binding'
        $vm | Should -Match '--binding \$config\.binding'
        $vm | Should -Match '--map "\$root\\render-label-map\.json"'
        $vm | Should -Not -Match 'Add-Member dataset_binding'
        $vm | Should -Match 'local_label_map\.py.*record'
        $vm | Should -Match '--output "\$root\\out"'
        $vm | Should -Match '--output "\$root\\sep"'
        $render | Should -Match 'Add-GeneratorRootArgs'
        $render | Should -Not -Match '\.\.\\\.\.\\\.\.\\\.\.\\68-impl'
        $render | Should -Match 'PRISM generator source is missing'
        $render | Should -Match 'outside the staged ROLI preset folder'
        $render | Should -Match 'outside the staged ROLI library'
    }
}

Describe 'generator root arguments' {
    BeforeAll {
        $source = Get-Content (Join-Path $PSScriptRoot 'render-vm.ps1') -Raw
        $ast = [System.Management.Automation.Language.Parser]::ParseInput(
            $source, [ref]$null, [ref]$null)
        foreach ($name in 'Get-OptionValues', 'Add-GeneratorRootArgs') {
            $function = $ast.Find({
                param($node)
                $node -is [System.Management.Automation.Language.FunctionDefinitionAst] -and
                    $node.Name -eq $name
            }, $true)
            Invoke-Expression $function.Extent.Text
        }
    }

    It 'passes two roots and one asset root as separate generator arguments' {
        $actual = Add-GeneratorRootArgs '--workers 4' `
            @('C:\Factory Library\Presets', 'D:\Other Presets') `
            'C:\Factory Library'
        $roots = @(Get-OptionValues '--preset-root' $actual @())
        $assets = @(Get-OptionValues '--asset-root' $actual @())

        $roots | Should -Be @('C:\Factory Library\Presets', 'D:\Other Presets')
        $assets | Should -Be @('C:\Factory Library')
        $actual | Should -Not -Match '"--preset-root .*--preset-root'
        $actual | Should -Not -Match '"--asset-root .*"'
    }
}
