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
        $startComplete = $task.IndexOf('function Test-RenderShardComplete')
        $endComplete = $task.IndexOf("`r`n`r`n# Runs one Python", $startComplete)
        Invoke-Expression $task.Substring($startComplete, $endComplete - $startComplete)

        $script:config = @{ start = 7; end = 8; processes = 1 }
        $script:root = 'C:\prism'
        $script:python = 'python.exe'
        function Write-Log {}
        function Send-Train {}
    }

    It 'throws after four attempts when a shard never produces output' {
        Mock Write-Log {}
        Mock Test-Path { $false }
        Mock Test-RenderShardComplete { $false }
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

    It 'requires a matching completion marker, not a shard archive alone' {
        $output = Join-Path $TestDrive 'out'
        New-Item -ItemType Directory $output | Out-Null
        Set-Content (Join-Path $output 'manifest.json') `
            '{"version":"factory-v6","count":80}'
        Set-Content (Join-Path $output '0007.npz') 'partial'
        Set-Content (Join-Path $output '0007.json') '[]'
        Test-RenderShardComplete $output 7 | Should -BeFalse
        Set-Content (Join-Path $output '0007.complete.json') `
            '{"version":"factory-v6","presets":[70,71,72,73,74,75,76,77,78,79],"clips":0}'
        Test-RenderShardComplete $output 7 | Should -BeTrue
        Set-Content (Join-Path $output '0007.complete.json') `
            '{"version":"wrong","presets":[70,71,72,73,74,75,76,77,78,79],"clips":0}'
        Test-RenderShardComplete $output 7 | Should -BeFalse
    }

    It 'checks the separate worker NPZ and rows without a render marker' {
        $output = Join-Path $TestDrive 'separate'
        New-Item -ItemType Directory $output | Out-Null
        Set-Content (Join-Path $output '0007.json') `
            '[{"preset":70,"variant":1}]'
        & $script:python -c `
            "import numpy as np; np.savez(r'$output\0007.npz', features=np.ones((1, 2)), grids=np.ones((1, 3)), pooled=np.ones((1, 4)))"
        Test-SeparateShardComplete $output 7 | Should -BeTrue
        & $script:python -c `
            "import numpy as np; np.savez(r'$output\0007.npz', features=np.ones((1, 2)), grids=np.ones((2, 3)))"
        Test-SeparateShardComplete $output 7 | Should -BeFalse
    }

    It 'uses the separation completion check for separation shards' {
        Mock Test-SeparateShardComplete { $true }
        Mock Test-RenderShardComplete { $false }
        Mock Start-Sleep {}
        Mock Get-Date { [datetime]::new(2026, 1, 1) }
        Mock Start-Process {
            [pscustomobject]@{ HasExited = $true }
        }

        { Invoke-Shards 'separate' @('worker.py') 'C:\separate' 1 0 } |
            Should -Not -Throw
        Should -Invoke Test-SeparateShardComplete -Times 1 -Exactly
        Should -Invoke Test-RenderShardComplete -Times 0 -Exactly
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
        $shardComplete = $taskAst.Find({
            param($node)
            $node -is [System.Management.Automation.Language.FunctionDefinitionAst] -and
                $node.Name -eq 'Test-RenderShardComplete'
        }, $true)
        Invoke-Expression $shardComplete.Extent.Text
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
        $run | Should -Match '--copy-sanitized'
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

    It 'rejects a sibling path outside the staged preset root' {
        $function = [System.Management.Automation.Language.Parser]::ParseFile(
            (Join-Path $PSScriptRoot 'render-vm.ps1'), [ref]$null, [ref]$null
        ).Find({
            param($node)
            $node -is [System.Management.Automation.Language.FunctionDefinitionAst] -and
                $node.Name -eq 'Test-PathInside'
        }, $true)
        Invoke-Expression $function.Extent.Text

        Test-PathInside 'C:\ROLI\Equator2\Factory Library\Presets-private' `
            'C:\ROLI\Equator2\Factory Library\Presets' | Should -BeFalse
        Test-PathInside 'C:\ROLI\Equator2\Factory Library\Presets\Standard' `
            'C:\ROLI\Equator2\Factory Library\Presets' | Should -BeTrue
    }
}
