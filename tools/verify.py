from pathlib import Path
import subprocess,os,tempfile
from PIL import Image, ImageCms
import numpy as np
root=Path(__file__).resolve().parents[1]
folder=root/'build/verification'
folder.mkdir(exist_ok=True)
a=Image.fromarray(np.random.default_rng(853).integers(0,256,(1360,2048,3),dtype=np.uint8))
for n in range(3): a.save(folder/f'rst{n}.jpg',quality=90,subsampling=n,restart_marker_rows=2)
a.save(folder/'plain.jpg',quality=90)
a.save(folder/'prog.jpg',progressive=True)
a.save(folder/'icc.jpg',icc_profile=ImageCms.ImageCmsProfile(ImageCms.createProfile('sRGB')).tobytes())
exif=Image.Exif();exif[274]=6
a.save(folder/'exif.jpg',exif=exif)
exif[274]=1;a.save(folder/'straight.jpg',exif=exif)
Image.new('RGBA',(300,301),(255,60,30,128)).save(folder/'alpha.png')
with tempfile.TemporaryDirectory() as tmp:
    subprocess.run([root/'build/Release/verify.exe',tmp],cwd=folder,check=True)
