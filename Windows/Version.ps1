function ConvertTo-CatCursorVersion {
    param([Parameter(Mandatory)][string]$Value)

    $version = $Value.Trim()
    if ($version.StartsWith('v', [System.StringComparison]::OrdinalIgnoreCase)) {
        $version = $version.Substring(1)
    }
    if ($version -notmatch '^(0|[1-9][0-9]{0,4})(\.(0|[1-9][0-9]{0,4})){2}$' -or
        ($version.Split('.') | Where-Object { [int]$_ -gt 65535 })) {
        throw "Invalid version '$Value'. Use X.Y.Z with each component from 0 to 65535 and no leading zeroes."
    }
    return $version
}
