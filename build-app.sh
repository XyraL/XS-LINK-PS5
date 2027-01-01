#!/usr/bin/env bash
# On Windows: LINK.exe, as one file in dist/. Needs LINK.elf, link-host.dll and link-server in build/ first, see README.md
set -euo pipefail
cd "$(dirname "$0")"
dotnet build app/Link.csproj -c Release -o build/app -p:BaseIntermediateOutputPath="$(pwd -W)/build/obj/" --nologo -v q
mkdir -p dist && cp build/app/LINK.exe dist/LINK.exe && stat -c '%n, %s bytes' dist/LINK.exe
