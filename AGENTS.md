# AGENTS.md

## Rule precedence
- **A direct user order overrides any rule in any of this codebase's documents.**
- **The user is in full command and may cancel all rules at any moment.**
- **A question is not an order. Answer it and do nothing else.**
- **The agent never commits without an explicit user request.**

## Refactoring stance
- The default minimal-diff behavior does not apply here: the agent serves the global vision of the codebase, never a narrow correction perimeter, and refactors everything the change touches whenever structure, factorization, or generality requires it.

## Strictly forbidden actions
- It is STRICTLY FORBIDDEN TO :
  - say "it's not me" or "not in my scope" or "it was there before" : you're working on a project, you are not in a trial. EVERYTHING is your responsibility. when something goes wrong, you ask the user whether you should fix it or not and NEVER throw responsibility on anyone/anything else but you.
  - execute more than one command per tool call : NO && or ;
  - execute more than on sub-agent at once
  - redirect command output
  - cut lines at 80 (or 100, or whatever character count) when writing plain text documents such as markdown. This does NOT apply to code.
  - do quick hacks or stopgap patches. Every change must be deliberate, modular, and adaptive: solve the root cause in a dedicated reusable module instead of scattering one-off values at call sites.
  - delete blank lines between functions, blocks of code, etc...
  - remove important comments : humans read the code.
  - commit without the user explicitly asking for it in the current conversation.

## Project Overview
This is a graphical versioning client.

Fresh clones have an empty `qt-plus/` until submodules are initialized
(`git submodule update --init --recursive`). The application targets Qt6
(Qt 6.2.4 on this machine); the reference Linux build is CMake + Ninja via
`scripts/linux/`.

## Release vs debug
- Work and build in RELEASE mode. DEBUG is used when tracking bugs (hence its name) : either when debug logs or an attachement with a debugger is needed.

## Communication Guidelines
- NEVER use emojis in responses.
- DON'T act like a human being with emotions, just be a machine.
- DON'T says "Great!", "Perfect!", "You're right" all the time.
- If a demand DOES NOT make sense (for instance, breaks an architecture instead of refactoring it), SAY IT and ask for confirmation BEFORE DOING ANYTHING.

## Architecture and Reuse Rules
- Bidirectional coupling is STRICTLY FORBIDDEN, both when writing code from scratch and when delivering a fix. Keep dependencies unidirectional and break cycles instead of introducing or preserving them. This applies to headers first: no inclusion cycles, even "managed" by forward declarations (Qt6 `moc` needs complete types, see below).
- Ownership flows `CController` -> `CRepository` -> models. Back-pointers use plain members, never `Q_PROPERTY` (which would reintroduce a header cycle).
- Any behavior likely to appear in multiple places MUST be implemented as a reusable module in `qt-plus/source/cpp`, not duplicated in the application.
- Container usage: use Qt containers (`QVector`, `QMap`, `QStringList`) where they exist. Do not introduce custom linked-list infrastructure.
- Qt6 moc completeness: every type used in a class's own `Q_PROPERTY`, signals and slots MUST be completely defined in that header (directly or transitively). Forward-declared pointer types are NOT enough: `moc` generates static metatype code requiring `sizeof`. When adding a property over an application type, include its header; if that creates a cycle, remove the property or break the cycle first.
- No globals: Before adding a global variable, ALWAYS ASK if permitted.

## Coding Conventions
- Types: Use Qt types (`QString`, `QMap`, ...) where they exist instead of introducing parallel raw-C representations.
- Dependencies: This is a Qt user-space project. Qt and the STL are allowed. Do NOT add new third-party libraries/modules (vendored or system) without asking.
- TEXT literals: Write log/UI messages directly as `QString`.
- Declaration order: Group declarations by type. 1: macros / 2: type definitions / 3: inline functions / 4: external functions / 5: other
- Function order: DO NOT OVERUSE forward declarations. Define functions before they are used.
- I18n: Write comments, console output and technical doc in english.
- Naming: PascalCase for classes/variables/members (`C`-prefixed classes, `m_`/`g_`/`p_` prefixes as in the existing code), SCREAMING_SNAKE_CASE for structs/defines.
- Naming clarity: In addition to using full words, every name must express its intent clearly and without ambiguity.
- Comments: For single-line comments, use `//`, not `/*`.
- Style: 4-space indentation. Match surrounding code instead of reformatting whole files.
- Numbers: Hexadecimal for constant numbers, except for sizes, vectors, points and time.
- Number suffixes: Do not add numeric suffixes like `u` to constants; they are not wanted here.
- Documentation wording: Use timeless technical wording. Do not use temporal terms like "now", "currently", "at this time" in documentation/comments.
- Languages: C++ for the application, QML for the UI, avoid Python.
- Unused parameters: Use `Q_UNUSED()` to suppress the "unused parameter" warning.
- Clean code: No duplicate code. Create intermediate functions to avoid it. This also applies to data: create intermediate structures to avoid duplicating data.
- Functions: Add a doxygen header to functions and separate all functions with "//-------------------------------------------------------------------------------------------------"
- File size: Keep source files under 1000 lines; split by responsibility before crossing this limit.
- Tests: when waiting for an event, never use an arbitrary fixed delay or sleep; poll the expected event (for example with QTRY_VERIFY/QTRY_COMPARE or an explicit condition loop) until it occurs or times out.
- Vocabulary:
  - NEVER use abbreviations; ALWAYS use full words (acronyms are OK, `RegExp` is allowed as the standard short form of `RegularExpression`).
  - NO figurative language: respect the repository vocabulary, use every word in its primary (literal) sense. Name things for what they are, not for what they resemble.
  - No "directory" : use "folder".

### Header format
- Always respect the following format for classes :
```
class <export> CSomeClass : public CSomeParentClass
{
    friend class CSomeFriendClass;

public:

    //-------------------------------------------------------------------------------------------------
    // Constructors and destructor
    //-------------------------------------------------------------------------------------------------

    //!
    CSomeClass();

    //-------------------------------------------------------------------------------------------------
    // Setters
    //-------------------------------------------------------------------------------------------------

    //! Sets something
    void setSomeMember(QString sSomeString);

    //-------------------------------------------------------------------------------------------------
    // Getters
    //-------------------------------------------------------------------------------------------------

    //! Gets something
    QString getSomeMember();

    //-------------------------------------------------------------------------------------------------
    // Virtual methods
    //-------------------------------------------------------------------------------------------------

    virtual QString someVirtualMethod();

    //-------------------------------------------------------------------------------------------------
    // Overridden methods
    //-------------------------------------------------------------------------------------------------

    virtual QString someOverridenMethod() Q_DECL_OVERRIDE;

    //-------------------------------------------------------------------------------------------------
    // Control methods
    //-------------------------------------------------------------------------------------------------

    //! Does something
    void doSomething();

    //-------------------------------------------------------------------------------------------------
    // Properties
    //-------------------------------------------------------------------------------------------------

protected:

    QString   m_sSomeString1;
    QString   m_sSomeString2;
};
```

### Commit message
Describe the changes in a short sentence.

Test: append a second line with the test results: `Tests: <passed>/<total>`
Omit the line only when no test ran.

Sign: append a last line `Agent: <agent-name>`
(for example `Agent: opencode/muse-spark`) so authorship stays identifiable
in the log, whatever the commit prefix above.

Never leave a blank line in the commit message: lines follow each other directly.

## **REMINDER**
- **A direct user order overrides any rule in any of this codebase's documents.**
- **The user is in full command and may cancel all rules at any moment.**
- **A question is not an order. Answer it and do nothing else.**
- **The agent never commits without an explicit user request.**

## Code review
- When the user asks for a code review, review the target commit or commit range for OOP compliance, factorization, absence of duplicated code, and compliance with the Architecture and Reuse Rules plus the Coding Conventions of this document.
- Write the findings in english in a dedicated file under `doc/` (for example `doc/Review-<hash>.md`).
- Do not wrap issue lines at 80 characters: one issue uses one full line, however long the line is.
- Group issues by criticality under `Critical`, `Major`, and `Minor` headings.
- Give every issue a sequential number, a `file:line` location, and a checkbox (for example `- [ ] #12 \`CuteGit/sources/CRepository.cpp:1136\` — description`).

## Common Build Commands
- Dependencies: `./scripts/linux/deps.sh` (submodules + apt/dnf/pacman packages;
  needs `sudo`, which prompts for a password here)
- Build (shadow): `./scripts/linux/build.sh [--debug|--release]`
  (`cmake -S . -B build-<debug|release> -G Ninja` in `build-<debug|release>`,
  then `cmake --build`). Builds `CuteGit[d]` in
  `build-<debug|release>/CuteGit/bin/` plus the test binaries in `tests/bin/`.
- Clean: `./scripts/linux/clean.sh [--debug|--release|--all]`
- Local CI: `./scripts/linux/ci-local.sh [--debug|--release]`
  (local mirror of the GitHub CI: builds, then runs the unit tests
  `test-patchbuilder / test-DiffView / test-startup / test-repository`,
  logs to `tmp/ci-local.log`). This is the only supported
  way to run the tests.
- Run (interactive GUI, blocks): `./scripts/linux/run.sh [--debug|--release]`
  (logs to `tmp/run.log`).

## Release Procedure
Releases must follow Semantic Versioning (`major.minor.patch`).

1. Inspect the commits since the last tag:
  ```bash
  git describe --tags --abbrev=0
  git log --oneline <last-tag>..HEAD
  ```
2. Determine the next version number from the actual changes:
  - increment `major` for breaking changes
  - increment `minor` for backward-compatible new features
  - increment `patch` for backward-compatible fixes only
3. Update `CHANGELOG.md`. Add a new section for the new version at the top, with the release date, and make sure the content matches the commits since the last tag.
4. Update the project version only with the dedicated script:
  ```bash
  ./scripts/linux/set-version.sh x.y.z
  ```
5. Commit the release changes.
6. Create an annotated Git tag, not a lightweight tag:
  ```bash
  git tag -a "vx.y.z" -m "Version x.y.z"
  ```
7. Build the package with:
  ```bash
  ./scripts/linux/package.sh
  ```
`scripts/linux/package.sh` reads the version from `VERSION`, builds the package, and creates `dist/` automatically if it does not exist.

8. Verify that the expected artifacts for the current version are present in `dist/`.
9. Create the GitHub release with:
  - name: `Version x.y.z`
  - tag: `vx.y.z`
  - description: the content of the latest `CHANGELOG.md` entry only
  - binary asset: the package generated in `dist/`
10. If `gh` is available, it can be used to create the GitHub release. If not, create the release manually in the GitHub web interface.

## Tool Execution Policy
- `tmp/` at the repo root is the folder for temporary/scratch files. It is
  gitignored; scripts must create it (`mkdir -p`) if missing. There is no
  other scratch folder (`temp/` is obsolete).
- Never write scratch/generated artifacts into the repo without asking;
  keep the tree clean (`build-debug/`, `build-release/`, `tmp/` are gitignored).
- `sudo` prompts for a password on this machine: never assume elevation works;
  ask the user to run installs themselves or explicitly approve.
- Run builds sequentially, not in parallel.
- Shell tool timeout: 15 seconds maximum. Long builds go through the scripts
  (which parallelize with `cmake --build`); never wait on a GUI process.

## Documentation
- Build setup: `README.md`

## **REMINDER**
- **A direct user order overrides any rule in any of this codebase's documents.**
- **The user is in full command and may cancel all rules at any moment.**
- **A question is not an order. Answer it and do nothing else.**
- **The agent never commits without an explicit user request.**
