$srcDir = "C:\Users\faraa\OneDrive\Desktop\glimmerdeep\src\audio"
$sfxOut = "C:\Users\faraa\OneDrive\Desktop\glimmerdeep-ds\audio"
$bgmOut = "C:\Users\faraa\OneDrive\Desktop\glimmerdeep-ds\nitrofs\bgm"

New-Item -ItemType Directory -Force -Path $sfxOut, $bgmOut | Out-Null

$bgmNames = @("menutheme", "lakeshrine", "suspicious", "darkcave", "bossmusic", "credittheme")

Get-ChildItem -Path $srcDir -Filter "*.ogg" | ForEach-Object {
    $base = $_.BaseName
    if ($bgmNames -contains $base) {
        $dst = Join-Path $bgmOut "$base.wav"
        & ffmpeg -y -loglevel error -i $_.FullName -ac 1 -ar 16000 -c:a pcm_s16le $dst
    } else {
        $dst = Join-Path $sfxOut "$base.wav"
        & ffmpeg -y -loglevel error -i $_.FullName -ac 1 -ar 11025 -c:a pcm_s16le $dst
    }
}

Write-Host "Audio conversion complete."

# SoundSystem.ts WebAudio oscillator tones (swing/hit/pickup/...) are pre-rendered into audio/tone_*.wav
& node (Join-Path $PSScriptRoot "gen_tone_sfx.mjs")
