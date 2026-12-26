#!/usr/bin/env python3
"""Turn readable steps into a mock script: words are typed, @x is a special step."""
import sys
R=[1088,1168,1248,1328,1408]
K={}
for i,c in enumerate("qwertyuiop"): K[c]=(int((i+.5)*107.2),R[1])
for i,c in enumerate("asdfghjkl"): K[c]=(int((i+.5)*1072/10.5),R[2])
for i,c in enumerate("zxcvbnm,."): K[c]=(int((i+2)*1072/10.5),R[3])
u=1072/11.4
K[' ']=(int(5.9*u),R[4])
S={'@enter':(int(10.4*u),R[4]),'@123':(int(.7*u),R[4]),'@abc':(int(.7*u),R[4]),'@hide':(int(8.6*u),R[4]),'@tap':(500,500),
   '@look':(60,R[0]),'@left':(150,500),'@quit':(70,R[0]),'@quityes':(260,R[3]),'@quitno':(800,R[3]),'@slot1':(260,R[0]),'@slot2':(800,R[0]),'@cancel':(500,R[4])}
for a in sys.argv[1:]:
    if a in S: print("tap %d %d"%S[a])
    elif a.startswith('@shot='): print("shot "+a[6:])
    elif a[:6] in ('@hold=','@slow='): print(a[1:5]+" "+a[6:].replace(',',' '))
    elif a.startswith('@key='): print("key "+a[5:])
    else:
        for c in a: print("tap %d %d"%K[c])
        print("tap %d %d"%S['@enter'])
