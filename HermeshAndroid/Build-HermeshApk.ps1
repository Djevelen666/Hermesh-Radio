param([string]$OutputName='Hermesh_0.1.29_android_auto_prototype.apk')
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot -Parent
$tools=Join-Path $root 'android-build-tools'
if(!(Test-Path $tools)) { $tools=Join-Path (Split-Path $root -Parent) 'android-build-tools' }
$jdk=(Get-ChildItem (Join-Path $tools 'jdk') -Directory | Select-Object -First 1).FullName
$bt=Join-Path $tools 'build-tools/android-15'
$env:JAVA_HOME=$jdk
$env:ANDROID_HOME=Join-Path $tools 'sdk'
$env:GRADLE_USER_HOME=Join-Path $tools 'gradle-cache'
$gradle=Join-Path $tools 'gradle-8.11.1/bin/gradle.bat'
if(!(Test-Path $gradle)) { throw "Gradle ontbreekt: $gradle" }
function Assert-BuildCommand { if($LASTEXITCODE -ne 0){throw "Bouwstap mislukt met code $LASTEXITCODE"} }
$oldJavaToolOptions=$env:JAVA_TOOL_OPTIONS
$env:JAVA_TOOL_OPTIONS=(($oldJavaToolOptions+' -Djavax.net.ssl.trustStoreType=Windows-ROOT -Djavax.net.ssl.trustStore=NONE').Trim())
Push-Location $PSScriptRoot
try { & $gradle --no-daemon clean assembleRelease; Assert-BuildCommand }
finally { Pop-Location; $env:JAVA_TOOL_OPTIONS=$oldJavaToolOptions }
$apk=Join-Path $PSScriptRoot 'build/outputs/apk/release/HermeshAndroid-release-unsigned.apk'
if(!(Test-Path $apk)) { throw "Ongetekende APK ontbreekt: $apk" }
$aligned=Join-Path $PSScriptRoot 'build/outputs/apk/release/HermeshAndroid-release-aligned.apk'
& (Join-Path $bt 'zipalign.exe') -f 4 $apk $aligned
Assert-BuildCommand
$private=Join-Path $root 'private-security'
if(!(Test-Path $private)) { $private=Join-Path (Split-Path $root -Parent) 'private-security' }
New-Item -ItemType Directory -Path $private -Force | Out-Null
$store=Join-Path $private 'Hermesh-Android-signing.p12'
$passwordFile=Join-Path $private 'apk-signing-password.dpapi'
try {
  if(!(Test-Path $store) -and !(Test-Path $passwordFile)) {
    $password=[Convert]::ToHexString([Security.Cryptography.RandomNumberGenerator]::GetBytes(32))
    $secure=ConvertTo-SecureString $password -AsPlainText -Force
    ConvertFrom-SecureString $secure | Set-Content -LiteralPath $passwordFile -NoNewline
  } else {
    if(!(Test-Path $store) -or !(Test-Path $passwordFile)){throw 'Onvolledige ondertekeningssleutel. Herstel de sleutel en het wachtwoordbestand.'}
    $secure=Get-Content -LiteralPath $passwordFile -Raw | ConvertTo-SecureString
    $password=[Net.NetworkCredential]::new('', $secure).Password
  }
  $env:HERMESH_ANDROID_STOREPASS=$password
  if(!(Test-Path $store)) {
    & (Join-Path $jdk 'bin/keytool.exe') -genkeypair -alias hermesh -keyalg RSA -keysize 3072 -validity 10000 -dname 'CN=Hermesh Android' -storetype PKCS12 -keystore $store -storepass:env HERMESH_ANDROID_STOREPASS -keypass:env HERMESH_ANDROID_STOREPASS
    Assert-BuildCommand
  }
  $output=Join-Path $root $OutputName
  & (Join-Path $bt 'apksigner.bat') sign --ks $store --ks-key-alias hermesh --ks-pass env:HERMESH_ANDROID_STOREPASS --key-pass env:HERMESH_ANDROID_STOREPASS --out $output $aligned
  Assert-BuildCommand
  & (Join-Path $bt 'apksigner.bat') verify --verbose $output
  Assert-BuildCommand
  $badging=@(& (Join-Path $bt 'aapt2.exe') dump badging $output)
  Assert-BuildCommand
  $badging | Select-Object -First 5
  Write-Output "APK gereed: $output"
} finally {
  Remove-Item Env:HERMESH_ANDROID_STOREPASS -ErrorAction SilentlyContinue
  $password=$null
  $secure=$null
}
