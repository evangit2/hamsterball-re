# Ice Ball — VERDICT (fresh tester, hbtestd slot-a, mod md5 6f247c8cb391b7f0cfe1c57d5b415737, 96827B)
CRASH: no. test_dll_mod verdict OK (ok=true crash=false exit=null rt 9.59s), 3 consecutive runs OK.
FEATURE-WORKS: yes. Player ball 0x54389A0 pid0 phys 0x5439608 (vt 0x4D8E10):
- friction phys+0xC68: BEFORE 0.555 → DURING 0.050 (two reads) → AFTER (+7s) 0.555 restored
- gravity phys+0xC78: BEFORE 26.0 → DURING 12.0 → AFTER 26.0 restored
Trigger: xdotool keydown space (level-trigger). Release restores. Cooldown enforced in code (6s).
FUN: 4/5 — ball visibly slides/floats in ice window; short burst fits race rhythm. Screenshot sanity: racing frame captured (64KB, size grew 55K→88K during drive/ice inputs).
BUGS: (1) g_ice_diag[] reads 0 from outside despite activation working — diag vars live in a different mapping than probed (export users unaffected; friction readback is ground truth). (2) First probe of diag used r-x header base (garbage); RW base fixed it for friction path. None affect gameplay.
OVERALL: PASS (no crash + friction drops to 0.05 + restores exactly + fun>=3).
Slot-a restored to stock fd5ec122f4dd201b3c3ef19e3058af81. Logs: t2/final4.log, shots t2/f2_*.png f3_after.png.
Install (Windows): rename stock bass.dll→bass_real.dll, copy this bass.dll next to Hamsterball.exe. Hold SPACE while racing = ice 4s, 6s cooldown.
