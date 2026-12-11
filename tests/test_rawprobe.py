# SPDX-License-Identifier: GPL-3.0-or-later
# Neutral geometric fixtures; no sensitive media needed for scanner test.
import csv, hashlib, io, pathlib, subprocess, sys, tempfile, zipfile
from PIL import Image
probe = pathlib.Path(sys.argv[1]).resolve()
im = Image.new('RGB', (37, 29), (30, 110, 180))
blobs=[]
for fmt,ext in [('JPEG','jpg'),('PNG','png'),('WEBP','webp'),('BMP','bmp')]:
    b=io.BytesIO(); im.save(b, format=fmt); blobs.append((ext,b.getvalue()))
z=io.BytesIO()
with zipfile.ZipFile(z,'w',compression=zipfile.ZIP_DEFLATED) as f: f.writestr('neutral.png',blobs[1][1])
blobs.append(('zip',z.getvalue()))
with tempfile.TemporaryDirectory() as tmp:
    path=pathlib.Path(tmp)/'fixture.raw'; data=bytearray(1048574); expected=[]
    for ext,blob in blobs:
        expected.append((len(data),len(blob),ext)); data.extend(blob); data.extend(b'\0'*137)
    path.write_bytes(data); before=hashlib.sha256(path.read_bytes()).hexdigest()
    for flag,expect in [('--images',expected[:-1]),('--archives',expected)]:
        run=subprocess.run([str(probe),flag,str(path)],check=True,capture_output=True,text=True)
        result=[(int(row['offset']),int(row['length']),row['format']) for row in csv.DictReader(io.StringIO(run.stdout))]
        assert result==expect,(result,expect)
        print(flag, 'PASS:',result)
    assert before==hashlib.sha256(path.read_bytes()).hexdigest()
    print('PASS: source SHA-256 unchanged; real neutral media and ZIP located at exact offsets.')
