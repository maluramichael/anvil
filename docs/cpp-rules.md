# C++ rules: 50 mistakes and how to avoid them

For people and AI agents who work on the game rebuilds that use anvil. C++17, down to Windows XP. How to keep the
structure clean is in [clean-code.md](clean-code.md). Each row: the mistake,
what to write instead, and what finds it. "Review" means that no tool finds it reliably, so look for it yourself.

Names in `code` in the last column are clang-tidy checks (19.1.5), `-W...` are clang or gcc warnings, C and a number are
MSVC warnings. ASan is AddressSanitizer, LSan its leak check, UBSan the one for undefined behaviour, TSan the one for
threads. "Broken files" is a test that damages input on purpose, see [How to find them](#how-to-find-them).

## Ten rules that prevent most of them

1. Every resource has one owner, and its destructor frees it.
2. Every variable has a value from the start.
3. Everything from a file or the network is wrong until it is checked: sizes, counts, offsets, order, depth.
4. Pointers, references, iterators and views never outlive what they point to.
5. No undefined behaviour "that works here". The next compiler breaks it.
6. The simulation gets fixed steps and seeded random numbers, and no result depends on time, addresses, hash order or threads.
7. State is passed in, not global. Calculation is apart from drawing, files and input.
8. An error is reported where it happens, with the file or object it is about. It is never swallowed.
9. Look for the existing helper first. One piece of knowledge is in one place.
10. A bug gets a test that fails before the fix and passes after it.

## Memory and ownership

| # | Mistake | Instead | Found by |
|---|---|---|---|
| 1 | Leak on an early return or an exception, because `delete`, `fclose` or `Release` is at the end | An owner frees it in its destructor: `std::vector`, `std::unique_ptr`, with a deleter for handles | LSan, CRT debug heap, `cppcoreguidelines-owning-memory` |
| 2 | Use after free: a raw pointer or reference to something already destroyed | Clear who owns it and who lives longer. Keep an index or an id when the owner may drop it | ASan |
| 3 | An iterator, pointer or reference into a `std::vector` is used after `push_back`, `resize` or `erase` | Take it again afterwards, use an index, or `reserve` when the size is known | ASan |
| 4 | `delete` for `new[]`, `free` for `new`, or the same thing freed twice | No `new`, `delete`, `malloc` at all | ASan, `cppcoreguidelines-no-malloc` |
| 5 | A class with a handle is copied, both copies free it | Members that manage themselves, so the class needs none of the five functions. A class that wraps a handle defines or deletes all five | `cppcoreguidelines-special-member-functions` |
| 6 | Deleted through a base class without a virtual destructor | `virtual ~Base() = default;`, or a protected destructor | `cppcoreguidelines-virtual-class-destructor` |
| 7 | Two `std::shared_ptr` that hold each other are never freed | One direction owns, the other is a `std::weak_ptr` or a plain pointer. Prefer `unique_ptr` | LSan, review |
| 8 | A lambda with `[&]` or `[this]` is stored and called when the object is gone | Capture values, or clear the callback in the destructor | ASan, review |
| 9 | `std::string_view`, a span or `c_str()` of a temporary | Views only as parameters. Store and return `std::string` | `bugprone-dangling-handle`, ASan |
| 10 | A graphics or sound resource outlives its device, or is not released before a Direct3D 9 `Reset` (everything in `D3DPOOL_DEFAULT`) | Owners in the right order: a member declared later is destroyed first. One place that releases and creates again | Direct3D debug runtime, review |

## Reading files and network data

| # | Mistake | Instead | Found by |
|---|---|---|---|
| 11 | Read past the end, because an offset or an index from the file is used as it is | A reader that checks every access and throws | ASan, broken files |
| 12 | `resize` or `reserve` with a count from the file: 16 damaged bytes ask for 4 GB | Compare with what the rest of the file can hold, then allocate | Broken files with `max_allocation_size_mb` |
| 13 | `offset + size > end` overflows and passes the check, above all with 32 bit | `offset > end \|\| size > end - offset` | Broken files, review |
| 14 | A pointer into the buffer is cast to a struct: alignment, padding, byte order | `memcpy` the single fields into variables | UBSan (`alignment`) |
| 15 | `front()`, `back()` or `[0]` of an empty container, because "the header always comes first" | Check for empty, then throw with a message | UBSan or a hardened standard library, broken files |
| 16 | Recursion as deep as the file wants, the stack ends | A limit for the depth, or a loop | Broken files |
| 17 | A loop without progress: a block of size 0, a link that points back | Every round moves on, or the number of rounds has a limit | Broken files with a time limit |
| 18 | A value from the file is cast to an `enum` or a `bool` and trusted | A `switch` with an error for unknown values, `!= 0` for `bool` | UBSan (`enum`, `bool`), broken files |
| 19 | A text field without a zero at the end | Read with a maximum length | ASan, `bugprone-not-null-terminated-result` |
| 20 | A half-written settings or save file after a crash | Write to a second file, then rename it over the first | Review |

## Numbers

| # | Mistake | Instead | Found by |
|---|---|---|---|
| 21 | Signed overflow, or a shift by the width of the type or more | Calculate in a wider type, or in `uint32_t` when it has to wrap as in the original | UBSan |
| 22 | `size() - 1` with an empty container gives a giant number | `i + 1 < size()`, or check for empty first | Review, ASan |
| 23 | Signed and unsigned compared or mixed: -1 becomes 4294967295 | One type, signed for arithmetic. Convert once, on purpose | `-Wsign-compare`, C4018, C4389 |
| 24 | Silent narrowing: `int` to `short`, `double` to `float`, `size_t` to `int` | `static_cast` after a range check | C4244, C4267, `-Wconversion` |
| 25 | `float` to `int` when the value does not fit or is NaN: undefined, and different on x86 and ARM | Limit it first. `!(x >= lo)` also catches NaN | UBSan (`float-cast-overflow`) |
| 26 | Division by zero or by a length of zero, NaN spreads through the whole state | Check the divisor, decide what the result is then | UBSan (`integer-divide-by-zero`, `float-divide-by-zero`) |
| 27 | Integer division that was meant to be a float: `1 / 2 * x` | Make one side a float | `bugprone-integer-division` |
| 28 | `==` with calculated floats, or one fixed epsilon for every size | A tolerance that fits the size of the values. `==` only for values that were assigned | `-Wfloat-equal`, review |
| 29 | Time added up in `float`: after some hours the steps get lost | Whole ticks or `double` | Review |
| 30 | `char` used as a number: signed on x86, unsigned on ARM Linux | `uint8_t` or `int8_t`. `unsigned char` for `isalpha` and the like | `bugprone-signed-char-misuse` |

## Logic and language traps

| # | Mistake | Instead | Found by |
|---|---|---|---|
| 31 | A variable or member without a value | A value at the declaration | `cppcoreguidelines-init-variables`, `cppcoreguidelines-pro-type-member-init`, MSan |
| 32 | Copied and only half changed: `x` twice, `j++` in the loop over `i`, the same operand on both sides | Do not copy, write a function. Read copied lines once more, the last one first | `misc-redundant-expression`, `-Wfor-loop-analysis` |
| 33 | `!flags & kMask`, `a & b == c`: another precedence than meant | Brackets around the bit test | `-Wparentheses`, `-Wlogical-not-parentheses` |
| 34 | The pointer is used first and checked for null after that | Check first. A reference where null makes no sense | `clang-analyzer-core.NullDereference`, UBSan (`null`) |
| 35 | Used after `std::move` | Give it a new value first, or do not use it | `bugprone-use-after-move` |
| 36 | A result is ignored: a failed write, an `HRESULT`, a `false` | `[[nodiscard]]`, `FAILED(hr)`, handle it or say why not | `-Wunused-result`, `bugprone-unused-return-value` |
| 37 | A function without `return` on one path, a `switch` without the new `enum` value | No `default` for an `enum class`, so that the compiler names what is missing | C4715, C4062, `-Wreturn-type`, `-Wswitch` |
| 38 | `override` forgotten, the function overrides nothing | Always `override` | `modernize-use-override`, `bugprone-virtual-near-miss` |
| 39 | An object of a derived class is copied into its base class and loses half | Pass by reference. Delete the copy of classes with virtual functions | `cppcoreguidelines-slicing` |
| 40 | `memset`, `memcpy` or `sizeof` with a pointer, swapped arguments or a class that is not plain data | `= {}`, `std::array`, `std::copy` | `bugprone-sizeof-expression`, `bugprone-suspicious-memset-usage`, `bugprone-undefined-memory-manipulation` |
| 41 | Global objects in different files need each other before `main` | Pass them in, or `constexpr` | ASan (`check_initialization_order`), review |
| 42 | `catch (...)` that does nothing, or an exception thrown in a destructor | Catch where you can do something, by `const&`. Destructors do not throw | `bugprone-empty-catch`, `performance-noexcept-destructor` |

## Threads and determinism

| # | Mistake | Instead | Found by |
|---|---|---|---|
| 43 | Two threads use the same variable, "it is only a flag" | `std::atomic` or a mutex. Best: each thread writes to a place of its own and one collects | TSan |
| 44 | `lock()` without `unlock()` on one path, two locks in different order, a callback under a lock | `std::lock_guard`, `std::scoped_lock` for several, callbacks after the lock | TSan, review |
| 45 | A `static` in a function on Windows XP: with `/Zc:threadSafeInit-` its first use is not safe between threads | Set it up before the threads start | Review |
| 46 | The simulation runs with the frame time, so it differs with every computer | Fixed steps, a limit for catching up, the picture is interpolated | A test that compares two runs |
| 47 | Another result per system: `sin` and `atan2` of the runtime, FMA, fast-math, x87 precision | Own angle functions, `-ffp-contract=off`, never fast-math, a hash over the state compared in the CI | A test that compares hashes |
| 48 | The result depends on the order of an `unordered_map`, on addresses, on `rand` or on the clock | Sort by a key of your own, seeded generator | A test that compares two runs |

## Structure and speed

| # | Mistake | Instead | Found by |
|---|---|---|---|
| 49 | The same knowledge in several places, files with thousands of lines, everything reachable through globals or singletons | One place per piece of knowledge, dependencies in one direction only, state passed in | Review, `cppcoreguidelines-avoid-non-const-global-variables` |
| 50 | Made faster on a guess, or slow without noticing: a search in a list inside a loop over the same list, `strlen` over the whole text for every token | Measure first, with a profiler. Then the algorithm, then the memory layout, then the details | Profiler |

GTA Online loaded for six minutes because of number 50. Two small changes took 70 % of it away.

## How to find them

Run these from the start, not at the end. Each finds what the others do not see.

| Tool | Where | What to know |
|---|---|---|
| Warnings as errors | MSVC `/W4 /WX`, clang and gcc `-Wall -Wextra -Werror` | Build with more than one compiler |
| clang-tidy | everywhere | `bugprone-*`, `clang-analyzer-*`, `performance-*` as errors |
| ASan | MSVC `/fsanitize=address`, clang, gcc | With MSVC it finds no leaks. For those there is the CRT debug heap (`re/leak_check.h`) |
| ASan with LSan | clang and gcc on Linux | Leak check is on by default there |
| UBSan | clang and gcc `-fsanitize=undefined` | Not in MSVC. `float-divide-by-zero` is extra. Use `-fno-sanitize-recover=all` in tests, otherwise it only prints |
| TSan | clang and gcc on Linux and macOS, `-fsanitize=thread` | 64 bit only, a build of its own, not together with ASan |
| Broken files | a test | Take good files, change values at seeded random places, read them. The only allowed answers are success or an exception. Together with ASan and UBSan, and `ASAN_OPTIONS=max_allocation_size_mb=512` |

When something is found: understand the cause, write the test that shows it, fix it at the place where all callers pass,
then search for the same pattern in the rest of the code.

Do not silence a tool. If it is really wrong, `// NOLINT(check-name): reason` at the line.

## How others do it

- **OpenMW**: dependencies flow in one direction only, no global variables, classes follow the rule of zero. What
  looks like a bug of the original counts as a feature until proven otherwise. Features and fixes are separate, reformat
  only lines you change.
- **OpenTTD**: stay faithful to the original gameplay. One scope per pull request, talk about larger refactoring first.
- **DevilutionX**: fixed-width types instead of `char`, larger changes to the structure are discussed first.
- **Box2D**: the same result on every platform is possible, but "easy to break", so it is tested in the CI.
- **John Carmack**: state that changes where nobody expects it causes most bugs. Pure functions, `const`, and static
  analysis over everything. He argues against cutting a plain sequence into many small functions, others want functions
  as short as possible. Our middle way: split along real steps, not to reach a number.

## Sources

- [C++ Core Guidelines](https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines): R.1, R.3, R.11, R.21, R.24 (ownership), C.20, C.21, C.35 (classes), F.43 (dangling), ES.46, ES.100 to ES.106 (numbers), E.6, E.16, E.18 (errors), I.2 (globals)
- [Abseil tips](https://abseil.io/tips/): 1 (`string_view`), 180 (dangling), 187 (`unique_ptr`)
- PVS-Studio on real game code: [Doom 3](https://pvs-studio.com/en/blog/posts/cpp/0120/), [qdEngine 1](https://pvs-studio.com/en/blog/posts/cpp/1119/), [qdEngine 2](https://pvs-studio.com/en/blog/posts/cpp/1123/)
- [Chromium, memory safety](https://www.chromium.org/Home/chromium-security/memory-safety/): about 70 % of the serious security bugs are memory errors, half of those use after free
- John Carmack: [static code analysis](https://www.gamedeveloper.com/programming/in-depth-static-code-analysis), [functional programming in C++](https://www.gamedeveloper.com/programming/in-depth-functional-programming-in-c-), [inlined code](https://cbarrete.com/carmack.html)
- Glenn Fiedler: [fix your timestep](https://gafferongames.com/post/fix_your_timestep/), [floating point determinism](https://gafferongames.com/post/floating_point_determinism/). Erin Catto: [determinism in Box2D](https://box2d.org/posts/2024/08/determinism/)
- Bruce Dawson: [comparing floating point numbers](https://randomascii.wordpress.com/2012/02/25/comparing-floating-point-numbers-2012-edition/)
- Robert Nystrom, Game Programming Patterns: [game loop](https://gameprogrammingpatterns.com/game-loop.html), [singleton](https://gameprogrammingpatterns.com/singleton.html), [data locality](https://gameprogrammingpatterns.com/data-locality.html)
- [How I cut GTA Online loading times by 70%](https://nee.lv/2021/02/28/How-I-cut-GTA-Online-loading-times-by-70/)
- Tools: [MSVC ASan](https://learn.microsoft.com/en-us/cpp/sanitizers/asan), [CRT debug heap](https://learn.microsoft.com/en-us/cpp/c-runtime-library/find-memory-leaks-using-the-crt-library), [UBSan](https://clang.llvm.org/docs/UndefinedBehaviorSanitizer.html), [TSan](https://clang.llvm.org/docs/ThreadSanitizer.html), [LSan](https://clang.llvm.org/docs/LeakSanitizer.html), [libFuzzer](https://llvm.org/docs/LibFuzzer.html), [threadSafeInit](https://learn.microsoft.com/en-us/cpp/build/reference/zc-threadsafeinit-thread-safe-local-static-initialization), [lost devices](https://learn.microsoft.com/en-us/windows/win32/direct3d9/lost-devices)
- Projects: [OpenMW](https://github.com/OpenMW/openmw/blob/master/CODESTYLE.md), [OpenTTD](https://github.com/OpenTTD/OpenTTD/blob/master/CONTRIBUTING.md), [DevilutionX](https://github.com/diasurgical/devilutionX/wiki/Code-Style)

Rows without a source among these come from working on the rebuilds.
