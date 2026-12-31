## Add a Starlight backend to pony-doc

Run `pony-doc --backend starlight` to generate an [Astro Starlight](https://starlight.astro.build/) site. You can search the documentation, browse types by module, and follow a source link to the line that declares a method.

For example, run these commands from the root of the ponyc repository with Node.js 22.23.4 or later and npm installed.

```sh
pony-doc --backend starlight examples/getting-started/helloworld
cd helloworld-starlight
npm install
npm run build
```

Astro writes the static site to `dist/`. Run `npm run dev` to view the documentation locally. MkDocs remains the default backend.
