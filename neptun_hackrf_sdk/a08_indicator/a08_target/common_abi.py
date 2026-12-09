#!/usr/bin/env python3
"""Run the unchanged E4B ABI gate with explicit stock/private command identity."""
import json,pathlib,shlex,sys,tempfile
STOCK="CMakeFiles/baseband_shared.dir/"
PRIVATE="CMakeFiles/neptun_indicator_shared.dir/"
TARGET="/firmware/baseband/event_m4.cpp"

def require(ok,msg):
    if not ok: raise ValueError(msg)

def command(row):
    return row.get("arguments") or shlex.split(row["command"])

def output(row):
    args=command(row)
    require(args.count("-o")==1 and args.index("-o")+1<len(args),"ABI output identity")
    return args[args.index("-o")+1]

def select(db):
    rows=[r for r in db if r["file"].endswith(TARGET)]
    stock=[r for r in rows if STOCK in output(r)]
    private=[r for r in rows if PRIVATE in output(r)]
    require(len(stock)==1 and len(private)<=1 and len(rows)==1+len(private),
            "ABI event_m4 command inventory is ambiguous")
    if private:
        a,b=stock[0],private[0]
        require(a["file"]==b["file"] and a["directory"]==b["directory"],
                "ABI private source/directory changed")
        old=command(a)
        normalized=[x.replace(PRIVATE,STOCK) for x in command(b)]
        j=0;extra=[]
        for x in normalized:
            if j<len(old) and x==old[j]:j+=1
            else:extra.append(x)
        require(j==len(old),"ABI private command changed original arguments")
        allowed=({"-Os","-falign-functions=2"},
                 {"-Os","-flto","-falign-functions=2"},
                 {"-O3","-flto","-falign-functions=2"})
        require(len(extra)==len(set(extra)) and set(extra) in allowed,
                "ABI private flags outside qualified optimization scope")
        for flag in extra:
            require(normalized.count(flag)==old.count(flag)+1,"ABI extra flag count")
        opt=[x for x in normalized if x in ("-O0","-O1","-O2","-O3","-Os","-Ofast","-Og")]
        require(opt and opt[-1]==("-Os" if "-Os" in extra else "-O3"),"ABI private optimization order")
    return stock[0],private

def selftest():
    def row(target,flags=()):
        return {"file":"/havoc"+TARGET,"directory":"/havoc/build/firmware/baseband",
                "arguments":["arm-none-eabi-g++","-mcpu=cortex-m4","-mfloat-abi=hard","-O3",
                             *flags,"-o",target+"event_m4.cpp.o","-c","/havoc"+TARGET]}
    a=row(STOCK);b=row(PRIVATE,("-Os","-flto","-falign-functions=2"))
    require(select([a])==(a,[]),"stock only")
    require(select([b,a])==(a,[b]),"stock and private")
    bad_cases=([b],[a,a],[a,b,b],[a,row("CMakeFiles/other.dir/")],
               [a,row(PRIVATE,("-Os","-flto","-falign-functions=2","-ffast-math"))],
               [a,row(PRIVATE,("-Os","-flto","-falign-functions=2","-mfloat-abi=soft"))])
    for bad in bad_cases:
        try:select(bad)
        except ValueError:continue
        raise ValueError("invalid ABI command inventory accepted")
    print("A09_COMMON_ABI_SCOPE_SELFTEST_PASS cases=8")

def main():
    sys.path.insert(0,"/abi_sdk")
    import abi_probe as a
    original=a.compile_one
    def probe(db,core,items):
        if core!="m4":return original(db,core,items)
        stock,private=select(db)
        stock_values=original([stock],core,items)
        if private:
            saved=a.OUT
            # Preserve unique canonical E4B artifact names. Keep the
            # private object, command and table under distinct names.
            with tempfile.TemporaryDirectory(prefix="neptun_abi_private_") as tmp:
                try:
                    a.OUT=pathlib.Path(tmp)
                    private_values=original(private,core,items)
                    a.require(private_values==stock_values,"private M4 ABI differs from stock")
                    for file in a.OUT.iterdir():
                        (saved/("private_event_"+file.name)).write_bytes(file.read_bytes())
                finally:
                    a.OUT=saved
        (a.OUT/"common_command_scope.json").write_text(json.dumps({
            "stock":stock,"private":private,"private_equal":bool(private)},indent=2)+"\n")
        return stock_values
    # Original 387-field validation, negative fixtures and report are
    # executed unchanged. Only unambiguous input selection is adapted.
    a.compile_one=probe
    try:a.main()
    finally:a.compile_one=original

if __name__=="__main__":
    if sys.argv[1:]==["--selftest"]:selftest()
    elif not sys.argv[1:]:main()
    else:raise ValueError("unexpected arguments")
