# sheet.py OUT.png COLS files... : test pictures side by side
import sys
from PIL import Image
f=sys.argv[3:];n=int(sys.argv[2]);r=(len(f)+n-1)//n;s=Image.new('RGB',(n*200,r*150))
for i,x in enumerate(f): s.paste(Image.open(x).resize((196,147)),((i%n)*200,(i//n)*150))
s.save(sys.argv[1])
