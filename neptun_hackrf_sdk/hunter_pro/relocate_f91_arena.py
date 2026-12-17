#!/usr/bin/env python3
"""F9.1 runtime arena relocation; exact input/output hashes from tested overlay."""
from pathlib import Path
import sys,hashlib
root=Path(sys.argv[1])
def edit(name,before,after,pairs):
    p=root/name
    assert hashlib.sha256(p.read_bytes()).hexdigest()==before,name+' input'
    s=p.read_text()
    for a,b,count in pairs:
        assert s.count(a)==count,(name,a)
        s=s.replace(a,b)
    assert hashlib.sha256(s.encode()).hexdigest()==after,name+' output'
    p.write_text(s)
edit('candidate/main.cpp','f3b5cdbfc25571192af9ed7f384eb1cd6c3f71f1a8e0067f93d0ad67fa0bb590','39a9b9352508b08f6750be7a3788b3f2d3163fbf7b4bdfd6210718ce3e6d91f2',[
('// Fixed file-backed display cache: no additional page allocations.\n// File-backed runtime data: same owner and lifetime as the old display arena.','// Runtime-only arena is owned by the single guarded HunterView allocation.\n// No additional page allocation or file-backed zero-filled workspace.',1),
('alignas(ViewArena) __attribute__((used,section(".data.ui.external_app.neptun_ui_lab.session_arena")))\nstatic uint8_t session_arena[sizeof(ViewArena)]={};','',1),
('explicit HunterView(NavigationView& nav,ViewArena& arena):nav_(nav),store_(arena.store),arena_(arena),','explicit HunterView(NavigationView& nav):nav_(nav),store_(arena_.store),',1),
('    hm::TopSessionStore& store_;','    ViewArena arena_{};hm::TopSessionStore& store_;',1),
('    ViewArena& arena_;uint32_t','    uint32_t',1),
('sizeof(session_arena)','sizeof(ViewArena)',2),
('    auto* arena=::new(static_cast<void*>(session_arena)) ViewArena{};\n    auto* view=::new(raw) HunterView(nav,*arena);','    auto* view=::new(raw) HunterView(nav);',1)])
edit('extract_ui.py','0e401ec396a1088ff4e22645f1d339a6134d9d1874539a479163cfefac6a1cc7','d417aa3196b4b27c941cd16b73c3e011e046c6df80efaa5db2d9f36c0225cddb',[('// Fixed file-backed display cache:','// Runtime-only arena is owned',1)])
edit('tests/test_shared_workspace.cpp','54537fda815946ad55c69fd06e7a4cee3e615f2895841b573562f2eee20dc36b','63a06b8cf77f75329df5f35f3895972d6f2e3efd6c6ac0d2774074eec44ae1fe',[(' auto* arena=::new(static_cast<void*>(session_arena)) ViewArena{};',' alignas(ViewArena) unsigned char storage[sizeof(ViewArena)];\n auto* arena=::new(static_cast<void*>(storage)) ViewArena{};',1)])
edit('tests/test_view_arena.cpp','2e96c8274420bec44936af61fd350dffeaa843f59aec61009015995e85fdc1f2','29644eed22648ed365e8a1e0befb4d70ad70a9a3fed906152646d496c69016ae',[('  auto* a=::new(static_cast<void*>(session_arena)) ViewArena{};','  alignas(ViewArena) unsigned char storage[sizeof(ViewArena)];\n  auto* a=::new(static_cast<void*>(storage)) ViewArena{};',1)])
edit('tests/test_launch_guard.cpp','abc0645f4c5e881c79f9338b257b024d73113b2bb694ebef807b0c0909e43171','e48c872b7b6c3360330b695bb09ed18b2f68672a04a9de2709da7842ad6114f3',[
('ViewArena& arena;explicit HunterView(NavigationView&,ViewArena& a):arena(a)','ViewArena arena{};explicit HunterView(NavigationView&)',1),
('sizeof(session_arena)','sizeof(ViewArena)',1),
('auto* marker=::new(static_cast<void*>(session_arena)) ViewArena{};marker->baseline()[0]=42;','ViewArena independent{};independent.baseline()[0]=42;',1),
('marker->baseline()','independent.baseline()',3)])
print('F91 runtime arena relocation: 5 exact source hashes PASS')
