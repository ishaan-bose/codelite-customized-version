# Run and debug (the user does it)
1. Menu Debug > Start / Continue Debugging starts the debugger. Menu Run > Run Without Debugging runs without it. The keys are written beside the menu entries.
2. The first time after an agent was started in the project, CodeLite asks: "Run normally" or "Run in the lock". Programs with a window need "Run normally". Then the program has all rights of the user.
3. If the user wants that you start programs: AI > Project AI Settings > Allow run. Risk: you write the code and also start it. Do not push the user to do this.
4. While the user debugs and the program is stopped, you help with: codelite-tools call-stack, variables, threads, do step-over. You can set breakpoints before: codelite-tools breakpoint <file>:<line>. Then ask the user to press F5.
5. If the user allowed run: codelite-tools debug starts the debugger in the lock. It needs the build type with debug information, usually Debug.
6. Python: open the file and press F5, no program and no build is needed. It uses the packages of `.venv`. CodeLite downloads the debugger itself (Tools > Set Up Python). If the user allowed you to run the project, start it with `codelite-tools debug <file.py>`, or one test with `codelite-tools debug <test_file.py> <test_name>` (`Class::name` for a method).
7. `codelite-tools run '<command>'` waits until the program ends. If your tool stops waiting first, the program still runs: see it with `codelite-tools program-output` and end it with `codelite-tools stop-run`.
8. Assembly (C, C++, Rust): while the debugger is stopped, the tab "Disassemble" of the debugger panel shows the current function (Debug > Debug Windows > Disassemble). Without the debugger, use `codelite-tools disassembly '<function>'`.
