"""Original facade lettering for the contemporary Ash Valley town; no font file is shipped."""
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

ROOT=Path(__file__).resolve().parents[1]
OUT=ROOT/'Assets/Textures/AshValley/Signs'
OUT.mkdir(parents=True,exist_ok=True)
LABELS={0:'ASH VALLEY GENERAL STORE',1:'HOLLOW CREEK DINER',2:'ASH VALLEY POST OFFICE',
    3:'ROUTE 19 AUTO SERVICE',4:'FUEL & SUPPLY',5:'VOLUNTEER FIRE STATION',
    8:'ASH VALLEY MUNICIPAL OFFICE',10:'MAIN STREET LAUNDRY',11:'VALLEY REPAIR WORKSHOP',26:'ASH VALLEY COMMUNITY HALL'}
FONT=Path('C:/Windows/Fonts/arialbd.ttf')
for index,label in LABELS.items():
    image=Image.new('RGBA',(1024,128),(35,57,48,255))
    draw=ImageDraw.Draw(image)
    draw.rectangle((5,5,1018,122),outline=(190,182,153,255),width=3)
    size=64
    while True:
        font=ImageFont.truetype(str(FONT),size) if FONT.exists() else ImageFont.load_default(size=size)
        box=draw.textbbox((0,0),label,font=font)
        if box[2]-box[0]<960: break
        size-=1
    x=(1024-(box[2]-box[0]))/2-box[0]
    y=(128-(box[3]-box[1]))/2-box[1]
    draw.text((x+1,y+2),label,font=font,fill=(18,29,25,255))
    draw.text((x,y),label,font=font,fill=(235,230,207,255))
    image.save(OUT/f'shop_{index}.png',optimize=True)
print(f'{len(LABELS)} facade signs saved in {OUT}')
