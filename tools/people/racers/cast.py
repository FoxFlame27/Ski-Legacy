# cast.py : who is who. extra: (kind,p0,p1,p2) 1 short hair 2 beanie 3 band 4 long hair 5 beard 6 neck warmer 7 scarf
FAIR=(.50,.300,.222); PALE=(.55,.345,.268); TAN=(.42,.240,.165); BROWN=(.27,.145,.095); OLIVE=(.45,.270,.180)
BR=(.050,.028,.016); DK=(.016,.012,.010); BLOND=(.33,.205,.095); GREY=(.36,.35,.34); RED=(.19,.062,.024); LB=(.12,.066,.032)
BLUE=(.10,.16,.20); GREEN=(.11,.15,.09); BROWNE=(.13,.075,.035); GREYE=(.15,.17,.18)
def w(fn,kind,*a,tw=1.0,**k): return [fn,a,k,kind,tw]
WOM=dict(fem=1,w=.95,jawW=.83,jawD=.4,chinW=.72,brow=.1,noseL=.92,noseW=.84,noseF=.7,noseUp=.7,lip=1.6,mouthW=.95,eyeOpen=1.28,eyeSize=1.03,neck=.84,adam=0,cheekbone=1.08,ear=.90,chinL=-.005,cheekfat=1.15)
WJ=dict(scale=.93,shoulders=.91,hips=1.05); WB=dict(chest=.95,waist=.87,hips=1.065,shoulders=.98,limb=.91,belly=.005,bust=.023,hand=.93,foot=.94)
def f(b,**k): d=dict(b); d.update(k); return d
JEANS=w('build_trousers','body','jeans'); SKIT=w('build_trousers','body','ski'); CORDS=w('build_trousers','body','cords'); HANDS=w('build_hand','hand',tw=1.4)
def boots(c='leather',a='charcoal',l='ochre'): return w('build_winter_boots','foot',{'color':c,'accent':a,'laces':l})
def skier(col,acc,trs,boot,scale=1.0,fem=False):
    return dict(J=dict(scale=scale,shoulders=.92,hips=1.04) if fem else dict(scale=scale),B=dict(WB if fem else dict(chest=1.025,waist=.98,limb=1.015),trouser_color=trs,shoe_kind='ski',grip=True),
      wear=[SKIT,w('build_ski_boots','footski',{'color':boot,'accent':col}),w('build_ski_shell','body',{'color':col,'accent':acc}),w('build_glove','hand',style={'color':'charcoal','grip':True},lin='charcoal')])
CAST={
 'fan_seller':dict(J=dict(),B=dict(trouser_color='charcoal',shoe_kind='low',belly=.006),wear=[w('build_trousers','body','uniform'),w('build_low_shoes','foot',{'color':'black','accent':'black','laces':'black'}),w('build_salesman_top','body',{'color':'navy'},tw=1.15),HANDS],
   face=dict(eyeOpen=1.08,jawW=1.02,smile=.35),skinc=FAIR,hair=BR,eye=BLUE,stubble=.30,extra=[(1,.013,0,2)],col={}),
 'fan_man':dict(J=dict(),B=dict(trouser_color='denim',belly=.010),wear=[JEANS,boots(),w('build_down_jacket','body',{'color':'navy'}),HANDS],
   face=dict(eyeOpen=1.08,jawW=1.02),skinc=FAIR,hair=BR,eye=BLUE,stubble=.55,extra=[(1,.013,0,2),(2,.15,0,0)],col={2:[(.045,.050,.058),(.30,.045,.035)]}),
 'fan_woman':dict(J=WJ,B=dict(WB,trouser_color='darkdenim'),wear=[JEANS,boots('leather','offwhite','charcoal'),w('build_wool_coat','coat',{'color':'camel','belt':True}),w('build_mitten','hand',style={'color':'burgundy'})],
   face=WOM,skinc=PALE,hair=(.085,.040,.018),eye=BROWNE,makeup=.35,extra=[(4,.17,0,2),(2,.35,1,0),(7,0,0,0)],col={2:[(.52,.47,.40)],7:[(.23,.030,.045)]}),
 'fan_elder':dict(J=dict(scale=.98),B=dict(trouser_color=(.085,.062,.044),belly=.045,waist=1.08,chest=1.03,hips=1.02,limb=1.025),wear=[CORDS,boots('leather','brown','brown'),w('build_parka','body',{'color':(.042,.058,.040)}),w('build_glove','hand',style={'color':'leather'})],
   face=dict(age=.85,brow=1.3,noseL=1.08,noseW=1.10,noseF=1.3,bridge=1.3,lip=.65,eyeOpen=.92,ear=1.12,hollow=.5,cheekfat=.8),skinc=(.48,.285,.208),hair=(.40,.385,.37),grey=.5,eye=GREYE,extra=[(1,.012,0,2),(2,.1,0,0),(5,.011,0,0)],col={2:[(.10,.075,.055)]}),
 'fan_girl':dict(J=dict(scale=.945,shoulders=.90,hips=1.04),B=dict(WB,waist=.84,trouser_color='darkdenim'),wear=[JEANS,boots('charcoal','offwhite','offwhite'),w('build_down_jacket','body',{'color':(.36,.035,.10)}),HANDS],
   face=f(WOM,w=.93,jawW=.80,noseL=.88,eyeOpen=1.34,cheekbone=1.12,mouthW=.98,smile=.5),skinc=PALE,hair=BLOND,eye=BLUE,makeup=.3,freckles=.3,extra=[(4,.19,0,3),(3,0,0,0),(6,0,0,0)],col={3:[(.62,.60,.56)],6:[(.55,.53,.50)]}),
 'fan_kid':dict(J=dict(scale=.74,shoulders=.92,head=1.17),B=dict(shoulders=.98,chest=.97,hips=.98,waist=1.01,limb=1.085,hand=1.02,foot=1.015,trouser_color='navy',shoe_kind='winter'),wear=[SKIT,boots('navy','charcoal','ochre'),w('build_down_jacket','body',{'color':'ochre'}),w('build_mitten','hand',style={'color':'navy'})],
   face=dict(child=1,fem=1,w=.97,jawW=.74,jawD=0,chinW=.65,brow=0,noseL=.78,noseW=.84,noseF=.15,noseUp=1,bridge=.1,lip=1.25,mouthW=.82,eyeOpen=1.4,eyeSize=1.04,neck=.70,adam=0,cheekfat=1.35,cheekbone=.8,ear=.92,chinL=-.012,foreh=.004,smile=.8),
   skinc=(.57,.355,.275),hair=LB,eye=BLUE,freckles=.5,extra=[(1,.013,0,2),(2,.2,1,0),(6,0,0,0)],col={2:[(.35,.030,.035),(.62,.60,.55)],6:[(.03,.06,.13)]}),
 'fan_lady':dict(J=dict(scale=.915,shoulders=.92,hips=1.08),B=dict(WB,waist=.98,belly=.018,trouser_color='charcoal'),wear=[JEANS,boots('black','charcoal','black'),w('build_wool_coat','coat',{'color':'burgundy','belt':False}),w('build_glove','hand',style={'color':'leather'})],
   face=f(WOM,age=.6,lip=1.15,cheekfat=1.0,noseL=1.0,jawW=.88,eyeOpen=1.12),skinc=(.51,.315,.240),hair=(.30,.288,.268),grey=.18,eye=GREEN,makeup=.45,extra=[(4,.145,0,2),(2,.1,0,0),(7,0,0,0)],col={2:[(.10,.10,.11)],7:[(.50,.47,.42),(.16,.15,.16)]}),
 'fan_teen':dict(J=dict(scale=.965,shoulders=.95),B=dict(chest=.92,waist=.88,limb=.92,trouser_color='charcoal'),wear=[JEANS,boots('charcoal','black','offwhite'),w('build_ski_shell','body',{'color':(.030,.22,.24),'accent':'navy'}),HANDS],
   face=dict(jawW=.92,jawD=.6,chinW=.85,brow=.6,noseL=.95,noseW=.92,lip=1.15,eyeOpen=1.2,neck=.90,adam=.6,cheekfat=1.1),skinc=OLIVE,hair=DK,eye=BROWNE,extra=[(1,.017,0,2),(2,.9,0,0)],col={2:[(.40,.17,.030)]}),
 'fan_skier':dict(skier('red','charcoal','black','charcoal'),face=dict(eyeOpen=1.06,jawW=1.0,noseL=1.04,cheekbone=1.05),skinc=TAN,hair=BR,eye=BROWNE,stubble=.75,extra=[(1,.008,0,0),(6,0,0,0)],col={6:[(.03,.035,.042)]},helmet=1,kit=['build_ski_helmet','build_goggles'],kitF=dict(helmet_colour=(.55,.55,.54),goggle_colour=(.02,.02,.025),strap_colour=(.05,.05,.06),lens_colour=(.16,.075,.025),goggles_up=True)),
 'police_officer':dict(J=dict(scale=1.01),B=dict(chest=1.025,waist=1.015,limb=1.01,trouser_color='navy2'),wear=[w('build_trousers','body','uniform'),boots('black','black','black'),w('build_uniform_jacket','body',lin='navy2'),w('build_glove','hand',style={'color':'black'})],
   face=dict(jawW=1.06,chinW=1.08,brow=1.1,eyeOpen=1.02),skinc=FAIR,hair=BR,eye=BLUE,stubble=.4,extra=[(1,.008,0,0)],kit=['build_police_cap'],kitF=dict()),
 'nurse':dict(J=WJ,B=dict(WB,shoe_kind='low',scrub_color='teal',scrub_trouser_color='teal',trouser_color='teal'),wear=[w('build_scrubs','body',lin='teal'),w('build_low_shoes','foot',{'color':'white','accent':'offwhite','laces':'white'})],
   face=f(WOM,w=.96,noseW=.88,eyeOpen=1.22),skinc=(.47,.285,.200),hair=DK,eye=BROWNE,makeup=.25,extra=[(4,.115,1,0)]),
 'doctor':dict(J=dict(scale=1.0),B=dict(waist=.97,shoe_kind='low',scrub_color=(.030,.060,.115),scrub_trouser_color=(.030,.060,.115),trouser_color=(.030,.060,.115)),wear=[w('build_scrubs','body',lin='navy'),w('build_low_shoes','foot',{'color':'white','accent':'offwhite','laces':'white'})],
   face=dict(jawW=.98,eyeOpen=1.06,noseL=1.04,age=.35),skinc=OLIVE,hair=(.06,.045,.038),grey=.35,eye=BROWNE,stubble=.5,extra=[(1,.012,1,0),(5,.004,0,0)]),
 'bot_blue':dict(skier((.020,.080,.26),'offwhite','charcoal','offwhite'),face=dict(eyeOpen=1.05),skinc=FAIR,hair=BR,eye=BLUE,stubble=.6,extra=[(1,.008,0,0),(6,0,0,0)],col={6:[(.03,.05,.10)]},helmet=1,kit=['build_ski_helmet','build_goggles'],kitF=dict(helmet_colour=(.02,.045,.12),lens_colour=(.20,.10,.03),goggles_up=False)),
 'bot_red':dict(skier('red','charcoal','offwhite','charcoal',.94,True),face=WOM,skinc=PALE,hair=LB,eye=BROWNE,extra=[(4,.17,0,0),(6,0,0,0)],col={6:[(.50,.48,.45)]},helmet=1,kit=['build_ski_helmet','build_goggles'],kitF=dict(helmet_colour=(.60,.59,.57),lens_colour=(.05,.12,.20),goggles_up=False)),
 'bot_green':dict(skier((.045,.20,.075),'charcoal',(.12,.105,.075),'black',1.03),face=dict(jawW=1.05,brow=1.1),skinc=TAN,hair=RED,eye=GREEN,extra=[(1,.008,0,0),(5,.010,0,0)],col={6:[(.03,.035,.042)]},helmet=1,kit=['build_ski_helmet','build_goggles'],kitF=dict(helmet_colour=(.025,.028,.032),lens_colour=(.18,.075,.025),goggles_up=True)),
 'bot_orange':dict(skier((.50,.135,.018),'navy','navy','offwhite',.955,True),face=f(WOM,jawW=.86,noseW=.9),skinc=OLIVE,hair=DK,eye=BROWNE,extra=[(4,.16,0,0),(6,0,0,0)],col={6:[(.50,.135,.018)]},helmet=1,kit=['build_ski_helmet','build_goggles'],kitF=dict(helmet_colour=(.03,.05,.09),lens_colour=(.22,.11,.03),goggles_up=True)),
}
CAST['bot_black']=dict(CAST['bot_green']); CAST['bot_purple']=dict(CAST['bot_orange'])   # (recoloured copies: recol.py)
CAST['nurse2']=dict(CAST['nurse']); CAST['fan_girl2']=dict(CAST['fan_girl'])

# ---- the ski racers: race suit, bib, race helmet (racer.py)
def race(col,fem=False,scale=1.0,**k):
    return dict(J=dict(scale=scale,shoulders=.92,hips=1.04) if fem else dict(scale=scale,shoulders=1.01),B=dict(WB,limb=.96,bust=.016,shoe_kind='ski',grip=True) if fem else dict(chest=1.03,waist=.98,limb=1.04,shoe_kind='ski',grip=True),
      wear=[w('build_ski_boots','footski',{'color':k.pop('boot','offwhite'),'accent':k.pop('bacc','charcoal')}),w('build_glove','hand',style={'color':'charcoal','grip':True},lin='charcoal')],race=col,helmet=1,kit=['build_goggles'],**k)
WHT=(.72,.72,.71); BLK=(.014,.015,.018)
CAST['racer_a']=race(dict(base=(.010,.045,.26),side=(.62,.63,.65),line=(.58,.020,.030),ink=WHT,style='sweep',bib=(.50,.018,.028),helm=((.012,.050,.28),WHT,(.58,.02,.03)),bar=1),face=dict(eyeOpen=1.05,jawW=1.02),skinc=FAIR,hair=BR,eye=BLUE,stubble=.4,extra=[(1,.008,0,0)],kitF=dict(helmet_colour=(.02,.04,.12),lens_colour=(.20,.10,.03),goggles_up=False))

def gog(l,h=(.02,.02,.025)): return dict(helmet_colour=h,lens_colour=l,goggles_up=False)
SH=[(1,.008,0,0)]; PONY=lambda l: [(4,l,0,0)]
CAST['racer_b']=race(dict(base=(.50,.016,.022),side=BLK,line=WHT,ink=WHT,style='chevron',bib=(.012,.040,.21),helm=((.52,.016,.022),BLK,WHT),bar=0),face=dict(jawW=1.05,brow=1.1,noseL=1.05),skinc=TAN,hair=DK,eye=BROWNE,stubble=.8,extra=SH,boot='red',kitF=gog((.05,.10,.18)),scale=1.02)
CAST['racer_c']=race(dict(base=(.010,.20,.23),side=(.012,.026,.075),line=WHT,ink=WHT,style='shards',bib=(.50,.018,.028),helm=((.62,.62,.61),(.010,.22,.25),(.012,.026,.075)),bar=1),True,.94,face=WOM,skinc=PALE,hair=BLOND,eye=BLUE,extra=PONY(.17),kitF=gog((.20,.06,.05)))
CAST['racer_d']=race(dict(base=(.022,.023,.027),side=(.66,.43,.010),line=(.60,.60,.58),ink=(.66,.43,.010),style='dots',bib=(.012,.040,.21),helm=((.025,.026,.030),(.68,.44,.010),WHT),bar=0),face=dict(jawW=.98,eyeOpen=1.08,noseW=1.08,lip=1.2),skinc=BROWN,hair=DK,eye=BROWNE,extra=SH,boot='charcoal',bacc='offwhite',kitF=gog((.22,.12,.02)),scale=.99)
CAST['racer_e']=race(dict(base=(.23,.012,.17),side=(.030,.018,.12),line=(.62,.50,.60),ink=WHT,style='sweep',bib=(.50,.018,.028),helm=((.24,.012,.18),(.62,.62,.61),(.030,.018,.12)),bar=1),True,.955,face=f(WOM,jawW=.86,noseW=.9),skinc=OLIVE,hair=DK,eye=BROWNE,extra=PONY(.16),kitF=gog((.05,.12,.16)))
CAST['racer_f']=race(dict(base=(.62,.16,.012),side=(.030,.033,.040),line=WHT,ink=WHT,style='shards',bib=(.012,.040,.21),helm=((.63,.16,.012),(.030,.033,.040),WHT),bar=0),face=dict(jawW=1.03,brow=1.15,noseL=1.08,cheekbone=1.06),skinc=FAIR,hair=RED,eye=GREEN,stubble=.6,extra=SH,boot='offwhite',kitF=gog((.03,.03,.035)),scale=1.03)
CAST['racer_g']=race(dict(base=(.60,.61,.60),side=(.012,.17,.060),line=(.55,.018,.026),ink=(.012,.12,.045),style='chevron',bib=(.50,.018,.028),helm=((.014,.19,.065),WHT,(.55,.018,.026)),bar=1),face=dict(eyeOpen=1.1,jawW=.95,noseL=.98),skinc=PALE,hair=LB,eye=BLUE,extra=SH,boot='offwhite',kitF=gog((.22,.10,.03)),scale=.98)
CAST['racer_h']=race(dict(base=(.13,.34,.58),side=(.016,.030,.12),line=(.60,.61,.62),ink=(.016,.026,.10),style='dots',bib=(.012,.040,.21),helm=((.016,.030,.12),(.14,.36,.60),WHT),bar=0),True,.93,face=f(WOM,w=.94,cheekbone=1.12,noseL=.9),skinc=FAIR,hair=LB,eye=BLUE,extra=PONY(.18),kitF=gog((.12,.05,.16)))
