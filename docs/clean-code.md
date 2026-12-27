# Clean code: structure, names, comments

For people and AI agents who work on the game rebuilds that use anvil. Mistakes that crash or leak are in
[cpp-rules.md](cpp-rules.md), this file is about code that stays easy to read and to extend.

One question decides most cases: **how much does somebody have to know to change this place safely?** Less is better.

## Variables

- A variable earns its line when it names something the expression does not say, when the value is used more than once,
  or when it is expensive. Otherwise write the expression where it is used.
- Declare it where it is first used, `const`, in the smallest scope. No variable that is reused for something else.
- Careful with `a() || b()`: with two variables in front, both calls always run.
- A member that is only valid during one function is a local variable or a parameter, not a member.

```cpp
// Noise: three names that say nothing new
const auto& cars = race.cars();
const auto count = cars.size();
const bool result = count > kMaxCars;
return result;

// Better
return race.cars().size() > kMaxCars;
```

## Functions

- One job, on one level: a function either decides the order of the steps or does one step.
- Split where a part has a purpose and a name of its own. Do not split a plain sequence only to make it shorter: when
  two parts can only be understood together, they belong together.
- Conditions that end the function come first, then the main path without nesting.
- More than four parameters: put what belongs together into a struct. No `bool` parameter, use an `enum class`.
- A function returns something or changes something. A name like `get_` or `is_` changes nothing.

## Classes

- A class protects a rule about its data (an invariant). Without such a rule it is a `struct`, and a function without
  state is a free function.
- Small outside, much inside. When the interface is as large as the content, the class only adds a layer.
- Composition before inheritance. Inheritance for things that are exchanged at run time, one level deep.
- A class that is described with "and" is two classes. Many members of which each function uses only a few are a sign too.

### Is a manager a code smell?

The name is. `SoundManager` does not say what the class does, so everything ends up in it. Ask what it really does:

| Instead of | Write |
|---|---|
| `TextureManager` that keeps loaded textures | `TextureCache` |
| `CarManager` that creates cars | `CarFactory`, or a function `make_car` |
| `RaceManager` that knows who leads | `RaceRanking` |
| `BulletManager` that moves bullets | nothing: a `std::vector<Bullet>` and `Bullet::update` |
| `Helper`, `Util`, `Common` | the topic: `angle.h`, `file.h` |

A class that owns several objects of one kind and has one clear job is fine. It is not global, whoever needs it gets it
passed in.

### ECS?

An entity component system stores entities as ids, their data as plain components and the behaviour in systems. It is
good for many objects in free combinations, for example a sandbox game with thousands of things.

For the rebuilds the answer is almost always no. The old games have a few fixed kinds of objects and a fixed order of
updates that we have to match. An ECS adds a framework and makes that order harder to see. Take from it what helps
anyway: plain data, behaviour in functions, composition, arrays of values for what is processed together. A real ECS only
after a discussion, with a measurement or a need that cannot be met otherwise, and then an existing library.

## Chains: `x->y()->z()->w()`

Each arrow is something this code has to know. When the structure in the middle changes, every chain breaks, and any link
may be null.

- Best: pass in what is needed. `draw_speed(float speed)` instead of `draw_speed(const Game&)` with
  `game.race().player().car().speed()`.
- Or ask the neighbour: `race.player_speed()`, when the question is a real one and more than one caller has it.
- Or tell instead of ask: `car.repair()` instead of reading its parts and writing the result back.
- Two callers in a row with the same start: name the common part once, `const Car& car = race.player().car();`.

Fine as they are: chains over plain data (`config.window.width`), builders, ranges and string functions that return the
same kind of thing. And do not overdo it: a class full of functions that only pass a call on is a smell as well.

## Extensible without a stock of code

- A new car, menu page or file type is added in one place. Tables of data instead of `if` chains, a `switch` over an
  `enum class` without `default`, so that the compiler names every place that is missing.
- Dependencies point in one direction: formats know no game, the game knows no graphics. No circles.
- Interfaces at the borders (graphics, sound, files, network), not inside. An interface with one implementation is only
  worth it for such a border or for tests.
- Build for what is needed today. Extension points for later are guesses, and most are wrong.
- Two similar places may stay. At the third, make one of them, when they change for the same reason. A wrong abstraction
  costs more than a copy: when it collects parameters and special cases, put the code back into the callers and start again.
  A value or a rule of the game is different: it is in one place from the start.

## Comments

Code says what happens. A comment says what the code cannot say. Everything else gets old, nobody updates it, and people
and agents then believe the comment instead of reading the code.

| Write | Do not write |
|---|---|
| a trap: "create after the window, the device needs the handle" | what the next line does |
| why it is like this, when the obvious way does not work | what a better name could say |
| where a fact comes from: address in the original, offset in the file format, measurement | history, names, dates: that is in git |
| an oddity of the original that must stay | code that is commented out |
| a promise of an interface the types do not show: unit, range, who owns it, may be null | headlines inside a function: make it a function |
| why a tool is silenced: `NOLINT(check): reason` | a comment on every function because "it should have one" |

- First try to say it in code: a name, a type, a constant, an `assert`, a test.
- Whoever changes code changes or deletes its comment in the same commit. A wrong comment is worse than none.
- Short. One sentence is mostly enough.
- For agents: read the code, not only the comments. When both disagree, the code is what runs. Find out which is right
  and correct the other one. Do not add comments that explain your change, that belongs in the commit message.

## Keep the change small and clean

- No leftovers: debug output, unused functions, files and includes, a second version "to be safe".
- No new helper before you searched for the old one.
- Include what you use: a file that calls `std::any_of` includes `<algorithm>` itself. Without it the file builds on one
  system, because another header happens to bring it, and breaks on the next one.
- Changed behaviour and cleaned-up structure are separate commits.
- Look at your whole diff once before you call it done. Delete every line that is not needed.

## Language

Everything other people see is in English: code, names, comments, commit messages, branches, issues, tickets, pull
requests, reviews, documents, messages to other developers and their agents. What you talk about with your own agent is up
to you. Texts that belong to the game itself keep their language.

## Sources

Where they disagree, this file takes the side that fits rebuilds of old games.

- Chains: [Law of Demeter](https://en.wikipedia.org/wiki/Law_of_Demeter), [message chains](https://refactoring.guru/smells/message-chains) and the opposite mistake, [middle man](https://refactoring.guru/smells/middle-man), Martin Fowler: [tell, don't ask](https://martinfowler.com/bliki/TellDontAsk.html) (he does not follow it strictly)
- Managers: Jeff Atwood: [I shall call it SomethingManager](https://blog.codinghorror.com/i-shall-call-it-somethingmanager/), Robert Nystrom: [singleton](https://gameprogrammingpatterns.com/singleton.html) (the bullet example)
- ECS: [ECS FAQ](https://github.com/SanderMertens/ecs-faq), [ECS back and forth](https://skypjack.github.io/2019-02-14-ecs-baf-part-1/), Robert Nystrom: [component](https://gameprogrammingpatterns.com/component.html)
- Variables and functions: [extract variable](https://refactoring.guru/extract-variable), [inline temp](https://refactoring.guru/inline-temp), [temporary field](https://refactoring.guru/smells/temporary-field), [long parameter list](https://refactoring.guru/smells/long-parameter-list)
- Abstraction: Sandi Metz: [the wrong abstraction](https://sandimetz.com/blog/2016/1/20/the-wrong-abstraction), [rule of three](https://en.wikipedia.org/wiki/Rule_of_three_(computer_programming))
- Comments and length of functions: [John Ousterhout and Robert C. Martin disagree in detail](https://github.com/johnousterhout/aposd-vs-clean-code/blob/main/README.md), [Stack Overflow on comments](https://stackoverflow.blog/2021/12/23/best-practices-for-writing-code-comments/), [comments tell you why](https://blog.codinghorror.com/code-tells-you-how-comments-tell-you-why/)
