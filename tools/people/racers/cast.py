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

# ---- the travellers in the trains and buses: fourteen more people, every one with their own head
BLACK=(.115,.058,.036); ASIA=(.52,.335,.225); INDIA=(.235,.128,.076); LATIN=(.38,.215,.140); WHITEH=(.62,.61,.59)
def specs(col=(.020,.017,.015),sq=0.,**k): return dict(kit=['build_glasses'],kitF=dict(glasses_colour=col,glasses_shape=sq,**k))
SHELL=lambda col,acc: w('build_ski_shell','body',{'color':col,'accent':acc}); DOWN=lambda col: w('build_down_jacket','body',{'color':col}); PARKA=lambda col: w('build_parka','body',{'color':col}); COAT=lambda col,b=False: w('build_wool_coat','coat',{'color':col,'belt':b})
GLOVE=lambda col: w('build_glove','hand',style={'color':col}); MITT=lambda col: w('build_mitten','hand',style={'color':col})
# a tall thin one with a long face, round glasses and a short greying beard
CAST['trav_a']=dict(J=dict(scale=1.035,shoulders=.97),B=dict(chest=.95,waist=.90,limb=.95,trouser_color='charcoal'),wear=[CORDS,boots('leather','brown','brown'),COAT((.030,.034,.040)),HANDS],
   face=dict(w=.93,jawW=.88,chinW=.86,chinL=.008,noseL=1.16,noseW=.92,noseF=1.35,bridge=1.35,cheekbone=1.12,cheekfat=.65,hollow=.6,brow=1.15,age=.4,foreh=.004,eyeOpen=1.0),skinc=PALE,hair=(.105,.085,.070),grey=.40,eye=GREYE,stubble=.3,extra=[(1,.016,1,0),(5,.006,0,0),(7,0,0,0)],col={7:[(.045,.080,.115),(.40,.38,.34)]},**specs((.028,.022,.018)))
# an older woman, round face, short white hair, red glasses
CAST['trav_b']=dict(J=dict(scale=.90,shoulders=.93,hips=1.10),B=dict(WB,waist=1.03,belly=.032,hips=1.09,limb=1.0,trouser_color='navy'),wear=[CORDS,boots('charcoal','charcoal','black'),DOWN((.045,.135,.110)),HANDS],
   face=f(WOM,w=1.03,age=.9,jawW=.98,jawD=.7,chinW=.95,cheekfat=1.55,noseL=1.02,noseW=1.02,noseUp=.2,lip=.85,eyeOpen=1.0,smile=.7,neck=.93),skinc=(.56,.355,.285),hair=WHITEH,grey=.1,eye=BLUE,makeup=.2,extra=[(1,.024,0,0)],**specs((.26,.018,.026),.35,glasses_thick=1.45,glasses_head=1.03))
# a young man, very dark skin, close hair, wide smile
CAST['trav_c']=dict(J=dict(scale=1.0,shoulders=1.02),B=dict(chest=1.03,waist=.93,limb=1.02,trouser_color='black'),wear=[JEANS,boots('offwhite','charcoal','charcoal'),SHELL('ochre','charcoal'),HANDS],
   face=dict(w=.97,jawW=1.0,jawD=.9,chinW=1.0,noseL=.92,noseW=1.34,noseF=.75,bridge=.55,lip=2.1,mouthW=1.12,cheekbone=1.15,eyeOpen=1.16,brow=.85,smile=.9),skinc=BLACK,hair=(.010,.008,.007),eye=(.055,.028,.014),stubble=.25,extra=[(1,.006,0,0)])
# a woman with long straight black hair
CAST['trav_d']=dict(J=dict(scale=.92,shoulders=.90,hips=1.03),B=dict(WB,waist=.84,trouser_color='black'),wear=[JEANS,boots('black','black','black'),DOWN('offwhite'),MITT('charcoal')],
   face=f(WOM,w=.99,jawW=.80,chinW=.66,cheekbone=1.14,cheekfat=1.25,noseL=.90,noseW=.94,noseF=.35,bridge=.35,eyeOpen=.95,eyeSize=1.0,eyeTilt=.09,eyeGap=1.05,lip=1.5,mouthW=.90,smile=.3),skinc=ASIA,hair=(.013,.010,.010),eye=(.060,.032,.018),makeup=.4,extra=[(4,.215,0,0)])
# a broad man with a big red beard and a beanie
CAST['trav_e']=dict(J=dict(scale=1.02,shoulders=1.04),B=dict(chest=1.08,waist=1.08,belly=.030,limb=1.06,trouser_color='denim'),wear=[JEANS,boots('leather','ochre','ochre'),PARKA((.115,.045,.022)),GLOVE('leather')],
   face=dict(w=1.05,jawW=1.15,jawD=1.2,chinW=1.15,noseL=1.02,noseW=1.22,noseF=1.15,brow=1.35,cheekfat=1.3,lip=.95,eyeOpen=.95,neck=1.10,smile=.4),skinc=(.56,.325,.245),hair=(.23,.075,.022),eye=GREEN,freckles=.25,extra=[(1,.012,0,2),(2,.45,0,0),(5,.017,0,0)],col={2:[(.050,.062,.075),(.40,.36,.28)]})
# a woman, dark skin, hair under a wide band
CAST['trav_f']=dict(J=dict(scale=.95,shoulders=.92,hips=1.06),B=dict(WB,waist=.90,trouser_color=(.115,.095,.070)),wear=[CORDS,boots('leather','camel','camel'),COAT((.30,.105,.020),True),HANDS],
   face=f(WOM,w=.96,jawW=.86,chinW=.78,cheekbone=1.18,cheekfat=1.0,noseL=.94,noseW=1.12,noseF=.6,bridge=.6,lip=2.2,mouthW=1.06,eyeOpen=1.26,eyeTilt=.05,smile=.4),skinc=(.170,.088,.054),hair=(.012,.009,.008),eye=(.050,.026,.014),makeup=.45,extra=[(4,.13,0,3),(3,0,0,0),(6,0,0,0)],col={3:[(.022,.030,.055)],6:[(.022,.030,.055)]})
# a bald man with a grey beard and square glasses
CAST['trav_g']=dict(J=dict(scale=.99),B=dict(waist=1.03,belly=.026,trouser_color='charcoal'),wear=[JEANS,boots('black','charcoal','charcoal'),SHELL((.022,.048,.095),(.30,.31,.32)),HANDS],
   face=dict(w=1.02,jawW=1.04,chinW=1.04,noseL=1.08,noseW=1.10,noseF=1.2,bridge=1.15,brow=1.25,age=.65,lip=.8,eyeOpen=.95,ear=1.10,cheekfat=1.05),skinc=(.52,.310,.225),hair=(.30,.29,.28),grey=.6,eye=BLUE,stubble=.35,extra=[(5,.010,0,0)],**specs((.012,.013,.015),1.,glasses_thick=1.5,glasses_head=1.02))
# a teenage girl, freckles, red hair, mustard beanie
CAST['trav_h']=dict(J=dict(scale=.89,shoulders=.89,hips=1.0),B=dict(WB,waist=.84,hips=1.0,limb=.88,bust=.014,trouser_color='denim'),wear=[JEANS,boots('burgundy','offwhite','offwhite'),DOWN((.190,.150,.330)),MITT('offwhite')],
   face=f(WOM,w=.92,jawW=.76,chinW=.66,noseL=.84,noseW=.80,noseUp=1.1,noseF=.4,cheekfat=1.3,eyeOpen=1.36,eyeSize=1.05,mouthW=.9,smile=.6,chinL=-.009),skinc=(.60,.385,.310),hair=(.27,.085,.026),eye=GREEN,freckles=1.0,extra=[(4,.18,0,2),(2,.8,0,0)],col={2:[(.46,.27,.035)]})
# a man in a suit coat, short black hair, square glasses
CAST['trav_i']=dict(J=dict(scale=.965),B=dict(chest=.98,waist=.95,limb=.97,trouser_color='charcoal'),wear=[w('build_trousers','body','uniform'),w('build_low_shoes','foot',{'color':'black','accent':'black','laces':'black'}),COAT((.115,.118,.122)),GLOVE('black')],
   face=dict(w=1.01,jawW=.98,jawD=.8,chinW=.92,cheekbone=1.16,cheekfat=1.0,noseL=.94,noseW=1.05,noseF=.55,bridge=.45,brow=.7,eyeOpen=.86,eyeTilt=.07,eyeGap=1.05,lip=1.15,mouthW=.96),skinc=(.47,.295,.190),hair=(.012,.010,.010),eye=(.050,.028,.016),extra=[(1,.021,1,0)],**specs((.010,.010,.011),.8,glasses_front=101.))
# a fair-haired man, square jaw, headband, sports jacket
CAST['trav_j']=dict(J=dict(scale=1.03,shoulders=1.05),B=dict(chest=1.06,waist=.95,limb=1.04,trouser_color='navy',shoe_kind='winter'),wear=[SKIT,boots('charcoal','ochre','charcoal'),SHELL((.55,.56,.55),'red'),GLOVE('charcoal')],
   face=dict(w=.98,jawW=1.14,jawD=1.35,chinW=1.18,chinF=.004,noseL=1.0,noseW=.98,noseF=1.05,brow=1.35,cheekbone=1.2,cheekfat=.75,hollow=.35,lip=.95,eyeOpen=1.0,neck=1.06,smile=.3),skinc=(.49,.285,.200),hair=(.36,.235,.115),eye=BLUE,stubble=.55,extra=[(1,.019,0,3),(3,0,0,0)],col={3:[(.32,.022,.028),(.60,.59,.56)]})
# a grandmother with a knitted hat and a bobble
CAST['trav_k']=dict(J=dict(scale=.885,shoulders=.91,hips=1.07),B=dict(WB,waist=1.0,belly=.024,limb=.96,trouser_color=(.060,.050,.062)),wear=[CORDS,boots('leather','brown','offwhite'),PARKA((.130,.055,.120)),MITT((.30,.25,.27))],
   face=f(WOM,w=.96,age=1.0,jawW=.90,chinW=.80,cheekfat=.85,hollow=.55,noseL=1.10,noseW=.98,noseF=1.05,noseUp=0,bridge=1.0,lip=.65,eyeOpen=.92,ear=1.05,smile=.8),skinc=(.50,.305,.232),hair=(.52,.51,.50),grey=.3,eye=BROWNE,extra=[(4,.125,0,2),(2,.25,1,0),(7,0,0,0)],col={2:[(.33,.24,.27),(.60,.57,.54)],7:[(.33,.24,.27)]})
# a man with thick black hair and a full short beard, brown skin
CAST['trav_l']=dict(J=dict(scale=.985),B=dict(chest=1.0,waist=1.0,belly=.012,trouser_color='darkdenim'),wear=[JEANS,boots('leather','camel','brown'),PARKA((.055,.085,.050)),HANDS],
   face=dict(w=.98,jawW=.98,chinW=.95,noseL=1.10,noseW=1.10,noseF=1.15,bridge=1.2,brow=1.2,lip=1.35,eyeOpen=1.18,eyeSize=1.03,cheekfat=.95),skinc=INDIA,hair=(.013,.010,.009),eye=(.055,.028,.014),stubble=.6,extra=[(1,.026,0,0),(5,.007,0,0),(7,0,0,0)],col={7:[(.42,.30,.10)]})
# a boy with dark curls and a girl with a pink band
KID=dict(child=1,fem=1,w=.97,jawW=.74,jawD=0,chinW=.65,brow=0,noseL=.78,noseW=.84,noseF=.15,noseUp=1,bridge=.1,lip=1.25,mouthW=.82,eyeOpen=1.4,eyeSize=1.04,neck=.70,adam=0,cheekfat=1.35,cheekbone=.8,ear=.92,chinL=-.012,foreh=.004,smile=.8)
CAST['trav_m']=dict(J=dict(scale=.70,shoulders=.92,head=1.19),B=dict(shoulders=.98,chest=.97,hips=.98,waist=1.01,limb=1.085,hand=1.02,foot=1.015,trouser_color='charcoal',shoe_kind='winter'),wear=[SKIT,boots('red','charcoal','offwhite'),DOWN((.030,.120,.300)),MITT('red')],
   face=dict(KID,noseW=1.0,lip=1.6,cheekfat=1.45,eyeOpen=1.36),skinc=(.230,.125,.078),hair=(.014,.010,.009),eye=(.055,.028,.014),extra=[(1,.027,0,0),(6,0,0,0)],col={6:[(.30,.022,.030)]})
CAST['trav_n']=dict(J=dict(scale=.77,shoulders=.90,head=1.15),B=dict(shoulders=.97,chest=.96,hips=.99,waist=.98,limb=1.04,hand=1.0,foot=1.0,trouser_color=(.110,.060,.130),shoe_kind='winter'),wear=[SKIT,boots('offwhite','burgundy','burgundy'),DOWN((.52,.150,.200)),MITT('offwhite')],
   face=dict(KID,w=.95,jawW=.72,cheekfat=1.2,noseL=.80,eyeOpen=1.42),skinc=(.60,.390,.300),hair=(.40,.265,.130),eye=GREEN,freckles=.3,extra=[(4,.15,0,3),(3,0,0,0),(6,0,0,0)],col={3:[(.56,.52,.50)],6:[(.56,.52,.50)]})
