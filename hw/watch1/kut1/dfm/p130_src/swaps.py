import pcbnew,sys
b=pcbnew.LoadBoard(sys.argv[1]); F=b.FindFootprintByReference
for a,c in (('C308','C609'),('C309','C303'),('C320','R205')):
    a,c=F(a),F(c); pa,oa,pc,oc=pcbnew.VECTOR2I(a.GetPosition()),a.GetOrientationDegrees(),pcbnew.VECTOR2I(c.GetPosition()),c.GetOrientationDegrees()
    assert a.GetLayer()==c.GetLayer()
    a.SetOrientationDegrees(oc); a.SetPosition(pc); c.SetOrientationDegrees(oa); c.SetPosition(pa)
pcbnew.SaveBoard(sys.argv[1],b)
