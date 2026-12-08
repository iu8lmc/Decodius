# ============================================================================
#  Decodius - Installa le AI locali facoltative
#    Voce      : ZONOS3 Mini "Lorenzo" (circa 1,1 GB, solo CPU, serve AVX2)
#    Decisioni : T-Decision 2B + llama.cpp (circa 2,2 GB, solo CPU, ~2,7 GB di RAM)
#    Cervello  : resta quello di Decodius (Ollama). Spartacus e' facoltativo:
#                vedi docs/AI.md e il parametro -SpartacusUrl.
#  Tutto va nella cartella utente di Decodius: non serve essere amministratore.
#  I modelli si scaricano dalle pagine ufficiali, con controllo dell'impronta.
# ============================================================================
param(
    [switch]$SenzaVoce,
    [switch]$SenzaDecisioni,
    [string]$ZonosZip = "",                 # zip del motore voce gia' scaricato
    [string]$SpartacusUrl = "",             # es. http://127.0.0.1:8090/v1 (server gia' attivo)
    [string]$SpartacusModello = "spartacus-veloce",
    [string]$Destinazione = (Join-Path $env:LOCALAPPDATA "Decodius\Decodius")
)
$ErrorActionPreference = "Stop"
$ProgressPreference = "SilentlyContinue"
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12

function Info($m){ Write-Host "  $m" -ForegroundColor Cyan }
function Ok($m){   Write-Host "  [OK] $m" -ForegroundColor Green }
function Warn($m){ Write-Host "  [!] $m" -ForegroundColor Yellow }

$ai = Join-Path $Destinazione "ai"
New-Item -ItemType Directory -Force -Path $ai | Out-Null

# Scarica un file (riprende se interrotto) e ne controlla l'impronta SHA-256.
function Get-File($url, $file, $sha) {
    if ((Test-Path $file) -and $sha -and (Get-FileHash $file -Algorithm SHA256).Hash -eq $sha) {
        Ok "gia' presente: $(Split-Path $file -Leaf)"; return
    }
    New-Item -ItemType Directory -Force -Path (Split-Path $file) | Out-Null
    Info "scarico $(Split-Path $file -Leaf)..."
    $parte = "$file.parte"
    & curl.exe -L --fail --retry 3 -C - -o $parte $url
    if ($LASTEXITCODE -ne 0) { throw "download non riuscito: $url" }
    if ($sha -and (Get-FileHash $parte -Algorithm SHA256).Hash -ne $sha) {
        Remove-Item $parte -Force
        throw "impronta diversa da quella attesa: $url"
    }
    Move-Item $parte $file -Force
}

# Scrive un file di configurazione (UTF-8 senza BOM) conservando l'eventuale precedente.
function Set-Config($nome, $righe) {
    $file = Join-Path $Destinazione $nome
    if (Test-Path $file) { Copy-Item $file "$file.prima" -Force }
    [IO.File]::WriteAllLines($file, [string[]]$righe, (New-Object Text.UTF8Encoding($false)))
    Ok "configurato $nome"
}

$errori = @()

if (-not $SenzaVoce) {
    try {
        Info "Voce ZONOS3 Mini 'Lorenzo' (Zyphra, Apache-2.0)"
        $z = Join-Path $ai "zonos3"
        if (-not (Test-Path "$z\zonos3-server.exe")) {
            $zip = $ZonosZip
            if (-not $zip) {
                $zip = Join-Path $ai "zonos3-win-x64.zip"
                Get-File "https://github.com/iu8lmc/Decodius/releases/download/v1.38/zonos3-win-x64.zip" $zip ""
            }
            Expand-Archive -Path $zip -DestinationPath $z -Force
        }
        $hf = "https://huggingface.co/Zyphra/ZONOS3-Mini/resolve/2921b8821772b0bd10a04456863d21abf9d2f283/gguf"
        Get-File "$hf/backbone-ptq.gguf" "$z\gguf\backbone-ptq.gguf" "66FCEB6D73A8C30BDE80249E4112BB308380AB7F3384FA11C8E4048115E4CEEC"
        Get-File "$hf/zac-keep2.gguf"    "$z\gguf\zac-keep2.gguf"    "834E5B70B88294AFC3C702A478487E0664DCC6B574C16FC6167D72444AABEAFD"
        $v = "$hf/voices/Italian"
        Get-File "$v/Lorenzo_it_M_1.codes.npy"     "$z\voci\Lorenzo_it_M_1.codes.npy"     "E25CC35719D796BA7ACE4A0EC563D159CFE31E978F78098B126B2A8C7F3FBC02"
        Get-File "$v/Lorenzo_it_M_1.embedding.npy" "$z\voci\Lorenzo_it_M_1.embedding.npy" "A355BB33B907130985B74EAE3FA05E4AA19D7FE7233F26C0416AFAD0726C2367"
        Get-File "$v/Lorenzo_it_M_1.mp3"           "$z\voci\Lorenzo_it_M_1.mp3"           "BE0F69F123A15D1C7C1100ABF94C6F1C649034F16239F2926A87F20550D2EBCB"
        Set-Config "decodius_voce.txt" @("zonos")
    } catch { $errori += "voce: $($_.Exception.Message)" }
}

if (-not $SenzaDecisioni) {
    try {
        Info "Modello di decisione T-Decision 2B (T-Tech, Apache-2.0)"
        $llama = Join-Path $ai "llama"
        if (-not (Get-ChildItem $llama -Filter llama-server.exe -Recurse -ErrorAction SilentlyContinue)) {
            $zip = Join-Path $ai "llama-cpu.zip"
            Get-File "https://github.com/ggml-org/llama.cpp/releases/download/b12966/llama-b12966-bin-win-cpu-x64.zip" $zip ""
            Expand-Archive -Path $zip -DestinationPath $llama -Force
            Remove-Item $zip -Force
        }
        $server = (Get-ChildItem $llama -Filter llama-server.exe -Recurse | Select-Object -First 1).FullName
        $modello = Join-Path $ai "T-Decision-1-2B-SystemOne-Q4_K_M.gguf"
        Get-File "https://huggingface.co/zaharinea/T-Decision-1-2B-SystemOne-GGUF/resolve/376b18e3c7c6e1850e63e4e54ef3fdfe54e7d759/T-Decision-1-2B-SystemOne-Q4_K_M.gguf" $modello "45A59E14B8E21FA6F5191B015FC062954DF8A7D6FF5B2B22A837C1D1C63C42B3"
        # elenco dei paesi DXCC per il pilota automatico (AD1C, country-files.com)
        Get-File "https://www.country-files.com/cty/cty.dat" "$ai\cty.dat" ""
        Set-Config "decodius_decision.txt" @(
            "# Modello di decisione. Per toglierlo: cancella o rinomina questo file e riavvia Decodius.",
            "server=$server", "model=$modello", "porta=5074",
            "# registro=si scrive in decodius_decision.log le frasi controllate, anche quelle ignorate",
            "registro=no")
    } catch { $errori += "decisioni: $($_.Exception.Message)" }
}

if ($SpartacusUrl) {
    Set-Config "decodius_provider.txt" @(
        "# Cervello locale compatibile OpenAI. Per tornare a Ollama: cancella o rinomina questo file.",
        "base_url=$SpartacusUrl", "api_key=locale", "model=$SpartacusModello")
}

Write-Host ""
if ($errori) { $errori | ForEach-Object { Warn $_ }; exit 1 }
Ok "Fatto. Chiudi e riapri Decodius."
