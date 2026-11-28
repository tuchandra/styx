import re, sys
from pathlib import Path
src = Path(sys.argv[1]).read_text()
C = Path(sys.argv[2])
def table(name):
    m = re.search(rf"mod\.{name} = \{{(.*?)\n\}}", src, re.S)
    body = re.sub(r"--[^\n]*", "", m.group(1))
    keys = re.findall(r'^\s*\[?"?(\w+)"?\]?\s*=', body, re.M)
    vals = re.findall(r'^\s*"([^"]+)"\s*,', body, re.M)
    return keys, vals
def check(label, paths):
    miss = [p for p in paths if not (C / p).exists()]
    print(f"{label:30} {len(paths)-len(miss)}/{len(paths)} present", ("missing e.g. " + ", ".join(map(str, miss[:4]))) if miss else "")
k,_ = table("AudioFileMappings"); check("audio banks", [f"Audio/FMOD/Build/Desktop/{n}.bank" for n in k])
_,v = table("BikFileNames")
check("bik 1080p", [f"Movies/{n}.bik" for n in v]); check("bik_atlas 1080p", [f"Movies/{n}.bik_atlas" for n in v])
check("bik 720p", [f"Movies/720p/{n}.bik" for n in v])
_,v = table("SjsonFileMappings"); check("sjson game data", [f"Game/{n.replace(chr(92)*2,'/').replace(chr(92),'/')}.sjson" for n in v])
k,_ = table("MapFileMappings"); check("map_text", [f"Maps/{n}.map_text" for n in k])
k,_ = table("SubtitleCsvFileNameMappings"); check("subtitle csv (en)", [f"Subtitles/en/{n}.csv" for n in k])
k,_ = table("VoiceoverFileNames"); print("voiceovers come from VO.fsb:", (C/"Audio/FMOD/Build/Desktop/VO.fsb").exists())
