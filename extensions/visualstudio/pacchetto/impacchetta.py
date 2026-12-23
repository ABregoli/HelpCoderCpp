#!/usr/bin/env python3
"""Crea HelpCoder.vsix, il pacchetto che aggiorna.bat installa in Visual Studio senza doverlo compilare.

Uso: impacchetta.py              compila (serve .NET SDK) e riscrive ../HelpCoder.vsix
     impacchetta.py --verifica   controlla solo che il pacchetto corrisponda ai sorgenti
"""
import hashlib, json, pathlib, subprocess, sys, tempfile, zipfile
import xml.etree.ElementTree as ET

ROOT = pathlib.Path(__file__).resolve().parent.parent
PACKAGE = ROOT / "HelpCoder.vsix"
DLL = "HelpCoder.VisualStudio.dll"
NS = {"v": "http://schemas.microsoft.com/developer/vsx-schema/2011"}


def fingerprint() -> str:
    """Impronta dei sorgenti, indipendente dai fine riga di Git."""
    h = hashlib.sha256()
    for f in [*sorted(ROOT.glob("*.cs")), ROOT / "source.extension.vsixmanifest"]:
        h.update(f.name.encode() + b"\0" + f.read_bytes().replace(b"\r\n", b"\n") + b"\0")
    return h.hexdigest()


def main() -> int:
    if "--verifica" in sys.argv:
        with zipfile.ZipFile(PACKAGE) as z:
            if z.comment.decode() == fingerprint():
                return 0
        print("HelpCoder.vsix non corrisponde ai sorgenti: esegui extensions/visualstudio/pacchetto/impacchetta.py")
        return 1

    manifest = (ROOT / "source.extension.vsixmanifest").read_bytes().replace(b"\r\n", b"\n")
    x = ET.fromstring(manifest)
    identity = x.find("v:Metadata/v:Identity", NS)
    id_, version = identity.get("Id"), identity.get("Version")
    title, description = x.findtext("v:Metadata/v:DisplayName", "", NS), x.findtext("v:Metadata/v:Description", "", NS)
    needs = {p.get("Id"): p.get("Version") for p in x.findall("v:Prerequisites/v:Prerequisite", NS)}

    with tempfile.TemporaryDirectory() as out:
        subprocess.run(["dotnet", "build", str(ROOT / "pacchetto/pacchetto.csproj"), "-c", "Release", "-o", out, "-v", "minimal", "-nologo"], check=True)
        dll = (pathlib.Path(out) / DLL).read_bytes()

    files = {"extension.vsixmanifest": manifest, DLL: dll}
    folder = "[installdir]\\Common7\\IDE\\Extensions\\HelpCoderCpp"
    size = sum(map(len, files.values()))
    files["manifest.json"] = json.dumps({
        "id": id_, "version": version, "type": "Vsix", "vsixId": id_, "extensionDir": folder,
        "files": [{"fileName": "/" + n, "sha256": None} for n in files],
        "installSizes": {"targetDrive": size}, "dependencies": needs}).encode()
    files["catalog.json"] = json.dumps({
        "manifestVersion": "1.1", "info": {"id": f"{id_},version={version}", "manifestType": "Extension"},
        "packages": [
            {"id": "Component." + id_, "version": version, "type": "Component", "extension": True, "dependencies": {id_: version, **needs},
             "localizedResources": [{"language": "en-US", "title": title, "description": description}]},
            {"id": id_, "version": version, "type": "Vsix", "payloads": [{"fileName": PACKAGE.name, "size": size}],
             "vsixId": id_, "extensionDir": folder, "installSizes": {"targetDrive": size}}]}).encode()
    files["[Content_Types].xml"] = (
        '<?xml version="1.0" encoding="utf-8"?><Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">'
        '<Default Extension="vsixmanifest" ContentType="text/xml" /><Default Extension="dll" ContentType="application/octet-stream" />'
        '<Default Extension="json" ContentType="application/json" /></Types>').encode()
    with zipfile.ZipFile(PACKAGE, "w", zipfile.ZIP_DEFLATED) as z:
        for name, data in files.items():
            z.writestr(zipfile.ZipInfo(name, (2026, 1, 1, 0, 0, 0)), data, zipfile.ZIP_DEFLATED)
        z.comment = fingerprint().encode()
    print(f"{PACKAGE} {version}, {PACKAGE.stat().st_size} byte")
    return 0


sys.exit(main())
