#Requires -RunAsAdministrator
# WindowPinch MSIX Installer
# Run this from an ADMIN PowerShell window

$ErrorActionPreference = "Stop"
$msixDir = "C:\Users\may\Desktop\WindowPinch\msix"
$msix = Join-Path $msixDir "WindowPinch.msix"
$cer = Join-Path $msixDir "WindowPinch_TestCert.cer"

Write-Host "============================================" -ForegroundColor Cyan
Write-Host " WindowPinch MSIX - Trust & Install" -ForegroundColor Cyan
Write-Host "============================================"
Write-Host ""

# Step 1: Trust the signing certificate
Write-Host "[1/3] Trusting signing certificate..." -ForegroundColor Yellow
certutil -addstore TrustedPeople $cer 2>&1 | Select-Object -Last 2
certutil -addstore Root $cer 2>&1 | Select-Object -Last 2
Write-Host "  Cert trusted" -ForegroundColor Green

# Step 2: Remove old version if any
Write-Host "[2/3] Removing previous installation (if any)..." -ForegroundColor Yellow
Get-AppxPackage -Name "Chinjure.WindowPinch" -ErrorAction SilentlyContinue | Remove-AppxPackage -ErrorAction SilentlyContinue
Write-Host "  Done"

# Step 3: Install
Write-Host "[3/3] Installing WindowPinch..." -ForegroundColor Yellow
Add-AppxPackage -Path $msix
Write-Host "  Installation complete!" -ForegroundColor Green

Write-Host ""
Write-Host "============================================" -ForegroundColor Cyan
Write-Host " INSTALLATION SUCCESSFUL!" -ForegroundColor Green
Write-Host " Find 'WindowPinch' in your Start Menu" -ForegroundColor Cyan
Write-Host "============================================"
