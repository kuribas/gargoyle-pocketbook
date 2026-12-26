#!/usr/bin/env python3
"""Turn readable steps into a mock script: words are typed, @x is a special step."""
import sys
R=[1088,1168,1248,1328,1408]
K={}
for i,c in enumerate("qwertyuiop"): K[c]=(int((i+.5)*107.2),R[1])
for i,c in enumerate("asdfghjkl"): K[c]=(int((i+.5)*1072/10.5),R[2])
for i,c in enumerate("zxcvbnm,."): K[c]=(int((i+2)*1072/10.5),R[3])
K[' ']=(560,R[4])
TABS=['@abc','@words','@compass','@123','@hide','@quit']
S={t:(int((i+.5)*1072/6),R[0]) for i,t in enumerate(TABS)}
S.update({'@enter':(958,R[4]),'@tap':(500,500),'@left':(150,500),'@quityes':(260,R[3]),'@quitno':(800,R[3]),
   '@slot1':(260,R[0]),'@slot2':(800,R[0]),'@cancel':(500,R[4]),'@examine':(90,R[1]),'@take':(268,R[1]),
   '@wdel':(776,R[4]),'@wenter':(960,R[4]),'@N':(268,R[1]),'@SE':(446,R[3]),'@look':(804,R[1]),'@undo':(982,R[1])})
for a in sys.argv[1:]:
    if a in S: print("tap %d %d"%S[a])
    elif a.startswith('@shot='): print("shot "+a[6:])
    elif a[:6] in ('@hold=','@slow='): print(a[1:5]+" "+a[6:].replace(',',' '))
    elif a.startswith('@raw='): print(a[5:])
    elif a.startswith('@type='):
        for c in a[6:]: print("tap %d %d"%K[c])
    elif a.startswith('@key='): print("key "+a[5:])
    else:
        for c in a: print("tap %d %d"%K[c])
        print("tap %d %d"%S['@enter'])
