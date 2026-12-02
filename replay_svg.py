"""Canvas SVG mínimo para inspecionar o mesmo desenho da GUI sem display."""
import math
from pathlib import Path
import xml.etree.ElementTree as ET


class SvgCanvas:
    def __init__(self, width, height):
        self.width,self.height=width,height
        self.operations=[]

    def delete(self, _): self.operations=[]
    def create_line(self,*args,**kw): self.operations.append(('line',args,kw))
    def create_rectangle(self,*args,**kw): self.operations.append(('rect',args,kw))
    def create_oval(self,*args,**kw): self.operations.append(('ellipse',args,kw))
    def create_polygon(self,*args,**kw): self.operations.append(('polygon',args,kw))
    def create_text(self,*args,**kw): self.operations.append(('text',args,kw))

    def save(self,path):
        path=Path(path)
        if path.suffix.lower()=='.png': return self.save_png(path)
        root=ET.Element('svg',xmlns='http://www.w3.org/2000/svg',width=str(self.width),height=str(self.height),
                        viewBox=f'0 0 {self.width} {self.height}')
        ET.SubElement(root,'rect',width='100%',height='100%',fill='#f8fafc')
        for kind,args,kw in self.operations:
            color=kw.get('fill') or 'none'
            style={'fill':color,'stroke':kw.get('outline') or 'none','stroke-width':str(kw.get('width',1))}
            if kind=='line':
                x,y,x1,y1=args
                attrs={'x1':str(x),'y1':str(y),'x2':str(x1),'y2':str(y1),'stroke':color,'stroke-width':str(kw.get('width',1))}
                if kw.get('dash'): attrs['stroke-dasharray']=','.join(map(str,kw['dash']))
                ET.SubElement(root,'line',**attrs)
                if kw.get('arrow'):
                    a=math.atan2(y1-y,x1-x); pts=[(x1,y1),(x1-10*math.cos(a)+4*math.sin(a),y1-10*math.sin(a)-4*math.cos(a)),(x1-10*math.cos(a)-4*math.sin(a),y1-10*math.sin(a)+4*math.cos(a))]
                    ET.SubElement(root,'polygon',points=' '.join(f'{u},{v}' for u,v in pts),fill=color)
            elif kind=='rect':
                x,y,x1,y1=args
                ET.SubElement(root,'rect',x=str(x),y=str(y),width=str(x1-x),height=str(y1-y),**style)
            elif kind=='ellipse':
                x,y,x1,y1=args
                ET.SubElement(root,'ellipse',cx=str((x+x1)/2),cy=str((y+y1)/2),rx=str((x1-x)/2),ry=str((y1-y)/2),**style)
            elif kind=='polygon':
                ET.SubElement(root,'polygon',points=' '.join(f'{args[i]},{args[i+1]}' for i in range(0,len(args),2)),**style)
            else:
                x,y=args; font=kw.get('font',('Sans',10)); size=font[1]*1.33
                lines=kw.get('text','').split('\n')
                top=y if kw.get('anchor')=='nw' else y-len(lines)*size/2
                text=ET.SubElement(root,'text',fill=color,**{'font-family':'DejaVu Sans, sans-serif','font-size':str(size),
                    'font-weight':'bold' if 'bold' in font else 'normal','text-anchor':'start' if kw.get('anchor')=='nw' else 'middle'})
                for i,line in enumerate(lines): ET.SubElement(text,'tspan',x=str(x),y=str(top+(i+1)*size)).text=line
        ET.ElementTree(root).write(path,encoding='utf-8',xml_declaration=True)

    def save_png(self,path):
        # Prévia opcional; a GUI e exportação SVG não dependem de Pillow.
        from PIL import Image,ImageDraw,ImageFont
        image=Image.new('RGB',(self.width,self.height),'#f8fafc'); draw=ImageDraw.Draw(image)
        for kind,args,kw in self.operations:
            fill=kw.get('fill') or None; outline=kw.get('outline') or None; width=max(1,round(kw.get('width',1)))
            if kind=='line':
                draw.line(args,fill=fill,width=width)
                if kw.get('arrow'):
                    x,y,x1,y1=args; a=math.atan2(y1-y,x1-x)
                    draw.polygon([(x1,y1),(x1-10*math.cos(a)+4*math.sin(a),y1-10*math.sin(a)-4*math.cos(a)),
                                  (x1-10*math.cos(a)-4*math.sin(a),y1-10*math.sin(a)+4*math.cos(a))],fill=fill)
            elif kind=='rect': draw.rectangle(args,fill=fill,outline=outline,width=width)
            elif kind=='ellipse': draw.ellipse(args,fill=fill,outline=outline,width=width)
            elif kind=='polygon': draw.polygon(args,fill=fill,outline=outline)
            elif kind=='text':
                font=kw.get('font',('Sans',10))
                suffix='-Bold' if 'bold' in font else ''
                f=ImageFont.truetype(f'/usr/share/fonts/truetype/dejavu/DejaVuSans{suffix}.ttf',round(font[1]*1.33))
                draw.multiline_text(args,kw.get('text',''),font=f,fill=fill,anchor='la' if kw.get('anchor')=='nw' else 'mm',align='center')
        image.save(path)
