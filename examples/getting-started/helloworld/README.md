# helloworld

A program running the classic "Hello, world." learning example.

## How to Compile

With a minimal Pony installation, in the same directory as this README file run `ponyc`. You should see content building the necessary packages, which ends with:

```console
...
Generating
 Reachability
 Selector painting
 Data prototypes
 Data types
 Function prototypes
 Functions
 Descriptors
Optimising
Writing ./helloworld.o
Linking ./helloworld
```

## How to Run

Once `helloworld` has been compiled, in the same directory as this README file run `./helloworld`. You should see a brief hello.

```console
$ ./helloworld
Hello, world.
```

## Program Modifications

Modify the program to say hello to a specific name by first commandline argument -- when no argument is given, default to the world.

```console
$ ./helloworld Ryan
Hello, Ryan.
```

```console
$ ./helloworld
Hello, world.
```

## Build the documentation with Starlight

Run these commands from this directory with `pony-doc`, Node.js 22.23.4 or later, and npm on your path.

```sh
pony-doc --backend starlight .
cd helloworld-starlight
npm install
npm run dev
```

Open the local URL that Astro prints. Select the `helloworld` module. Follow `Main.create` to the constructor, then follow its source link to the line that declares it.

## Link to the standard library

Run this command in the directory that contains `main.pony`. Use a fresh output directory.

```sh
pony-doc --external link -o api .
```

Open `api/helloworld-docs/docs/helloworld-Main.md`. The link for the constructor's `Env` parameter goes to the standard library site. To generate a local page for `Env` instead, use `--external include`.
