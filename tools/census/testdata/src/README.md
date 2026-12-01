# Fixture sources

Built with zig 0.16 (no Microsoft files involved):

    zig cc -target x86-windows-gnu -mcpu=pentium_mmx -O2 -shared -nostdlib \
      -Wl,--entry=DllMain@12 -Wl,--subsystem,windows,--major-subsystem-version,4,--minor-subsystem-version,0 \
      -o ../k32test.dll k.c k.def
    zig dlltool -m i386 -d noname.def -l libk32test.a
    zig cc -target x86-windows-gnu -mcpu=pentium_mmx -O1 -nostdlib -Wl,--entry=start@0 \
      -Wl,--subsystem,console,--major-subsystem-version,4,--minor-subsystem-version,0 \
      -o ../app.exe app.c -L. -lk32test -lkernel32
