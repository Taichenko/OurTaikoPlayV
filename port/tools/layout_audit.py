"""Report anchored positions, sizes and pivots from Unity scene/prefab YAML (local, not world coordinates)."""
import re,sys
from pathlib import Path
for file in sys.argv[1:]:
    records=re.split(r'^--- !u!',Path(file).read_text(encoding='utf-8-sig'),flags=re.M)
    names={}
    for block in records:
        if block.startswith('1 &'):
            m=re.search(r'  m_Name: (.*)',block)
            if m:names[block.splitlines()[0][3:]]=m[1]
    for block in records:
        if not block.startswith('224 &'):continue
        obj=re.search(r'm_GameObject: \{fileID: (\d+)',block)
        if not obj:continue
        vals=re.findall(r'm_(?:AnchoredPosition|SizeDelta|Pivot): \{x: (.*?), y: (.*?)\}',block)
        print(names.get(obj[1],'?'),*['%s,%s'%v for v in vals])
