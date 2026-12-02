#!/usr/bin/env python3
"""Visualizador local de nós móveis e entregas DENM registradas pelo ns-3."""
import argparse
from pathlib import Path
import time
from network_replay import Replay, RSU, resolve_prefix

COLORS = dict(rsu='#2563eb', relay='#d97706', received='#16a34a',
              candidate='#9333ea', shadow='#e05260', idle='#64748b')


def draw_network(canvas, replay, now, width, height, *, trail=.35, reference=0,
                 direct=True, relay=True, labels=True, wide=False, selected=None):
    """Renderizador Canvas compartilhado com a prévia SVG sem display."""
    canvas.delete('all')
    bounds = (-115, 315, -215, 215) if wide else (-25, 170, -85, 65)
    xmin, xmax, ymin, ymax = bounds
    scale = min((width-45)/(xmax-xmin), (height-45)/(ymax-ymin))
    ox, oy = (width-scale*(xmax-xmin))/2, (height-scale*(ymax-ymin))/2
    def xy(x,y): return ox+(x-xmin)*scale, oy+(ymax-y)*scale
    def rect(x0,y0,x1,y1,**kw):
        a,b = xy(x0,y1); c,d = xy(x1,y0)
        return canvas.create_rectangle(a,b,c,d,**kw)
    for x in range(int(xmin)//25*25, int(xmax)+1, 25):
        canvas.create_line(*xy(x,ymin),*xy(x,ymax),fill='#e2e8f0')
    for y in range(int(ymin)//25*25, int(ymax)+1, 25):
        canvas.create_line(*xy(xmin,y),*xy(xmax,y),fill='#e2e8f0')
    rect(-100,-4,300,4,fill='#cbd5e1',outline='')
    rect(96,-200,104,200,fill='#cbd5e1',outline='')
    canvas.create_line(*xy(-100,0),*xy(300,0),fill='white',dash=(6,5))
    canvas.create_line(*xy(100,-200),*xy(100,200),fill='white',dash=(6,5))
    b = replay.scene['building']
    if b['enabled']:
        for x in range(-20,220):
            if replay.in_shadow(x+.5,-1.6):
                rect(x,-3.2,x+1,0,fill='#fecaca',outline='')
        rect(b['xmin'],b['ymin'],b['xmax'],b['ymax'],fill='#a77b5b',outline='#785239',width=2)
        canvas.create_text(*xy((b['xmin']+b['xmax'])/2,(b['ymin']+b['ymax'])/2),
                           text='PRÉDIO\n15 m',fill='white',font=('Sans',11,'bold'),justify='center')
    canvas.create_text(*xy(121,17),text='Cruzamento\n(100, 0)',fill='#475569',font=('Sans',10))
    recent = replay.recent(now,trail,reference)
    states = {}
    for e in recent:
        if e['event'] in ('candidate','relay_tx','rx_relay','suppressed','cancel_recheck','cancel_departure'):
            states[e['node']] = e['event']
    # Só desenha enlaces observados; endpoints nas posições do envio/recepção.
    for tx, rx in replay.links(now,trail,reference,direct,relay):
        color = COLORS['rsu'] if rx['hop'] == 0 else COLORS['relay']
        canvas.create_line(*xy(tx['x'],tx['y']),*xy(rx['x'],rx['y']),fill=color,
                           width=1.5 if rx['hop']==0 else 2.5,arrow='last',arrowshape=(9,11,4))
    coords = {}
    for node in [*replay.tracks, RSU]:
        if node != RSU and not replay.active(node,now): continue
        x,y = replay.position(node,now); px,py = xy(x,y)
        if not (xmin <= x <= xmax and ymin <= y <= ymax): continue
        coords[node]=(px,py)
        state = states.get(node)
        color = COLORS['shadow'] if replay.in_shadow(x,y) else COLORS['idle']
        color = {'candidate':COLORS['candidate'], 'relay_tx':COLORS['relay'],
                 'rx_relay':COLORS['received']}.get(state,color)
        if node==RSU:
            color=COLORS['rsu']
            canvas.create_polygon(px,py-10,px-10,py+9,px+10,py+9,fill=color,outline='white',width=2)
        else:
            canvas.create_oval(px-5,py-5,px+5,py+5,fill=color,outline='white',width=1)
        if selected == node:
            canvas.create_oval(px-10,py-10,px+10,py+10,outline='#0f172a',width=2)
        if labels or node==RSU or state=='relay_tx':
            canvas.create_text(px,py+18,text='RSU' if node==RSU else str(node),
                               fill='#0f172a',font=('Sans',9,'bold'))
    canvas.create_text(16,16,anchor='nw',text=f't = {now:07.3f} s',fill='#0f172a',font=('Sans',14,'bold'))
    canvas.create_text(16,height-25,anchor='nw',text='Setas = entregas observadas · posições interpoladas a cada 100 ms',
                       fill='#475569',font=('Sans',9))
    return coords


class NetworkViewer:
    def __init__(self, root, replay):
        import tkinter as tk
        from tkinter import ttk
        self.root,self.replay=root,replay
        useful=replay.first_useful_reception()
        self.now=max(0,(useful['reference_ms']/1000 if useful else 1)-.03)
        self.playing=False; self.last=time.monotonic(); self.selected=None
        self.coords={}; self.updating=False
        root.title('DENM · Replay da rede | '+replay.prefix.name)
        root.geometry('1260x800'); root.minsize(980,650)
        root.configure(bg='#f8fafc')
        header=ttk.Frame(root,padding=(14,10)); header.pack(fill='x')
        ttk.Label(header,text='DENM • RSU → veículo → veículos na sombra',font=('Sans',15,'bold')).pack(anchor='w')
        ttk.Label(header,text='Replay dos eventos ns-3. Azul: RSU  |  Laranja: retransmissão  |  Verde: recebeu via relay  |  Roxo: candidato  |  Vermelho: sombra').pack(anchor='w',pady=(5,0))
        controls=ttk.Frame(root,padding=(14,4)); controls.pack(fill='x')
        self.playbutton=ttk.Button(controls,text='▶ Reproduzir',command=self.toggle); self.playbutton.pack(side='left')
        ttk.Button(controls,text='Início',command=lambda:self.seek(0)).pack(side='left',padx=4)
        ttk.Button(controls,text='Próximo relay',command=self.next_relay).pack(side='left')
        ttk.Label(controls,text=' Velocidade ').pack(side='left')
        self.speed=tk.StringVar(value='0.25')
        ttk.Combobox(controls,textvariable=self.speed,values=['0.05','0.1','0.25','0.5','1','2','5'],width=5,state='readonly').pack(side='left')
        self.direct=tk.BooleanVar(value=True); self.relay=tk.BooleanVar(value=True)
        self.labels=tk.BooleanVar(value=False); self.wide=tk.BooleanVar(value=False)
        for label,var in [('RSU',self.direct),('Relay',self.relay),('IDs',self.labels),('Mapa completo',self.wide)]:
            ttk.Checkbutton(controls,text=label,variable=var,command=self.render).pack(side='left',padx=5)
        options=ttk.Frame(root,padding=(14,4)); options.pack(fill='x')
        ttk.Label(options,text='Atualização (referenceTime em ms; 0 = todas): ').pack(side='left')
        self.reference=tk.StringVar(value='0')
        self.refbox=ttk.Spinbox(options,from_=0,to=120000,increment=1000,textvariable=self.reference,width=9,command=self.render)
        self.refbox.pack(side='left'); self.refbox.bind('<Return>',lambda e:self.render())
        ttk.Label(options,text='  Persistência visual: ').pack(side='left')
        self.trail=tk.StringVar(value='0.35')
        trailbox=ttk.Combobox(options,textvariable=self.trail,values=['0.05','0.15','0.35','0.7'],width=5,state='readonly')
        trailbox.pack(side='left'); trailbox.bind('<<ComboboxSelected>>',lambda e:self.render())
        ttk.Label(options,text=' s (não altera atrasos ou resultados)').pack(side='left')
        body=ttk.Frame(root,padding=(10,4)); body.pack(fill='both',expand=True)
        self.canvas=tk.Canvas(body,bg='#f8fafc',highlightthickness=0)
        self.canvas.pack(side='left',fill='both',expand=True)
        self.canvas.bind('<Configure>',lambda e:self.render()); self.canvas.bind('<Button-1>',self.select)
        side=ttk.Frame(body,width=300,padding=(12,2)); side.pack(side='right',fill='y'); side.pack_propagate(False)
        self.stats=tk.StringVar(); ttk.Label(side,textvariable=self.stats,justify='left',font=('Sans',11)).pack(anchor='w',pady=(0,12))
        ttk.Label(side,text='Eventos recentes · clique num nó para filtrar',wraplength=275).pack(anchor='w')
        self.details=tk.Text(side,width=36,height=25,bg='#fff',font=('monospace',9),wrap='word',relief='flat')
        self.details.pack(fill='both',expand=True,pady=8)
        ttk.Button(side,text='Limpar seleção de nó',command=self.clear_selection).pack(anchor='w')
        bottom=ttk.Frame(root,padding=(14,6)); bottom.pack(fill='x')
        self.clock=tk.DoubleVar(value=self.now)
        self.slider=ttk.Scale(bottom,from_=0,to=replay.duration,variable=self.clock,command=self.on_slider)
        self.slider.pack(fill='x')
        ttk.Label(bottom,text='Espaço: reproduzir/pausar  •  →: +50 ms  •  ←: −50 ms  •  N: próximo relay').pack(anchor='w')
        root.bind('<space>',lambda e:self.toggle()); root.bind('<Right>',lambda e:self.seek(self.now+.05))
        root.bind('<Left>',lambda e:self.seek(self.now-.05)); root.bind('<n>',lambda e:self.next_relay())
        self.render(); root.after(30,self.tick)

    def reference_value(self):
        try: return max(0,int(self.reference.get()))
        except ValueError: return 0

    def render(self):
        self.coords=draw_network(self.canvas,self.replay,self.now,max(200,self.canvas.winfo_width()),
            max(200,self.canvas.winfo_height()),trail=float(self.trail.get()),reference=self.reference_value(),
            direct=self.direct.get(),relay=self.relay.get(),labels=self.labels.get(),wide=self.wide.get(),selected=self.selected)
        r=self.replay
        active=sum(r.active(n,self.now) for n in r.tracks)
        self.stats.set(f'Tempo: {self.now:.3f} / {r.duration:g} s\nVeículos ativos: {active}\n\n'
            f'Envios RSU: {r.count("source_tx",self.now)}\nRetransmissões: {r.count("relay_tx",self.now)}\n'
            f'Tentativas suprimidas: {r.count("suppressed",self.now)}\n\n'
            f'Resultado FINAL da execução:\nPDR na sombra: {r.summary["shadow_pdr"]*100:.1f}%\n'
            f'Entregas recuperadas: {r.summary["shadow_recovered"]}')
        es=r.recent(self.now,2,self.reference_value())
        es=[e for e in es if (self.selected is None and e['event']!='rx_direct') or
            (self.selected is not None and (e['node']==self.selected or e['sender']==self.selected))][-18:]
        self.details.configure(state='normal'); self.details.delete('1.0','end')
        names={'source_tx':'RSU envia','relay_tx':'RETRANSMITE','candidate':'candidato','suppressed':'suprimido',
               'rx_direct':'recebe da RSU','rx_relay':'recebe via relay'}
        for e in reversed(es):
            node='RSU' if e['node']==RSU else f'carro {e["node"]}'
            self.details.insert('end',f'{e["time"]:.6f}s · {node}\n{names.get(e["event"],e["event"])} · ref {e["reference_ms"]}\n\n')
        self.details.configure(state='disabled')

    def clear_selection(self): self.selected=None; self.render()
    def select(self,event):
        near=sorted(((x-event.x)**2+(y-event.y)**2,n) for n,(x,y) in self.coords.items())
        self.selected=near[0][1] if near and near[0][0]<225 else None; self.render()
    def toggle(self):
        if self.now>=self.replay.duration: self.seek(0)
        self.playing=not self.playing; self.last=time.monotonic()
        self.playbutton.configure(text='⏸ Pausar' if self.playing else '▶ Reproduzir')
    def seek(self,value):
        self.now=max(0,min(self.replay.duration,float(value)))
        self.updating=True; self.clock.set(self.now); self.updating=False; self.render()
    def on_slider(self,value):
        if not self.updating: self.now=float(value); self.render()
    def next_relay(self):
        # Avança além do relay que já está prestes a ocorrer.
        target=self.replay.next_relay(self.now+.081)
        if target is not None: self.seek(max(0,target-.08))
    def tick(self):
        current=time.monotonic()
        if self.playing:
            self.seek(self.now+min(.2,current-self.last)*float(self.speed.get()))
            if self.now>=self.replay.duration:
                self.playing=False; self.playbutton.configure(text='▶ Reproduzir')
        self.last=current; self.root.after(30,self.tick)


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('results',type=Path)
    parser.add_argument('--mode',help='Prefixo: denm, sem-predio, predio-sem-relay ou predio-com-relay')
    parser.add_argument('--preview',type=Path,help='Salvar prévia SVG (ou PNG com Pillow), sem abrir janela')
    parser.add_argument('--time',type=float,help='Instante inicial ou da prévia (s)')
    args=parser.parse_args()
    try: replay=Replay(resolve_prefix(args.results,args.mode))
    except (OSError,ValueError) as error: parser.exit(1,f'{error}\n')
    if args.preview:
        from replay_svg import SvgCanvas
        # Depois da recepção do primeiro relay, incluindo as setas efetivamente observadas.
        rx=replay.first_useful_reception()
        t=args.time if args.time is not None else (rx['time']+.01 if rx else 1)
        canvas=SvgCanvas(1100,760)
        draw_network(canvas,replay,t,1100,760,labels=True)
        canvas.save(args.preview); print(args.preview); return
    import tkinter as tk
    try: root=tk.Tk()
    except tk.TclError as error:
        parser.exit(1,f'Não foi possível abrir a janela: {error}\nExecute no terminal da sessão gráfica. Os traces permanecem salvos.\n')
    viewer=NetworkViewer(root,replay)
    if args.time is not None: viewer.seek(args.time)
    root.mainloop()


if __name__=='__main__': main()
