primitive _StarlightProject
  // Link destinations can change even when the page text stays the same.
  // Force Astro to render each page against the current list of pages.
  fun package_json(): String =>
    """
    {
      "private": true,
      "type": "module",
      "scripts": {
        "dev": "astro dev --force",
        "build": "astro build --force",
        "preview": "astro preview"
      },
      "dependencies": {
        "@astrojs/markdown-remark": "7.4.0",
        "@astrojs/starlight": "0.43.4",
        "@expressive-code/plugin-line-numbers": "0.44.4",
        "astro": "7.5.6",
        "unist-util-visit": "5.1.0"
      }
    }
    """

  fun collection(): String =>
    """
    import { defineCollection } from 'astro:content'
    import { glob } from 'astro/loaders'
    import { docsSchema } from '@astrojs/starlight/schema'
    import site from '../site.json'

    // Only load pages from this run, even after --include-private.
    const pages = site.sidebar.flatMap(group =>
      group.items.map(item => item.slug + '.md'))

    export const collections = {
      docs: defineCollection({
        loader: glob({
          base: './src/content/docs',
          pattern: ['index.md', ...pages],
          generateId: ({ entry }) => entry.slice(0, -3),
        }),
        schema: docsSchema(),
      }),
    }
    """

  fun config(): String =>
    """
    import { defineConfig } from 'astro/config'
    import { unified } from '@astrojs/markdown-remark'
    import starlight from '@astrojs/starlight'
    import { pluginLineNumbers } from '@expressive-code/plugin-line-numbers'
    import { visit } from 'unist-util-visit'
    import site from './site.json'

    // Authors use the original Markdown filename. The project escapes
    // special bytes as ~HH on disk and %HH in Markdown destinations.
    const pages = new Map()
    for (const group of site.sidebar) {
      for (const { slug } of group.items) {
        pages.set(decodeURIComponent(slug.replaceAll('~', '%')), slug)
      }
    }

    function ponyMarkdown() {
      return (tree, file) => {
        const prefix = file.basename === 'index.md' ? './' : '../'
        visit(tree, ['link', 'definition'], node => {
          const match = /^(?:\.\/)?([^?#]+)\.md([?#].*)?$/.exec(node.url)
          if (!match) return
          let name
          try {
            name = decodeURIComponent(match[1])
          } catch {
            return
          }
          const slug = pages.get(name)
          if (slug) node.url = prefix + slug + '/' + (match[2] ?? '')
        })
        // Expressive Code strips blank lines from the start of a block.
        visit(tree, 'code', node => {
          if (node.meta !== 'source') return
          const first = node.value.split('\n').findIndex(s => s.trim())
          node.meta = 'showLineNumbers startLineNumber=' + (first + 1)
        })
      }
    }

    const keywords = [
      'actor', 'as', 'be', 'box', 'break', 'class', 'compile_error',
      'compile_intrinsic', 'consume', 'continue', 'do', 'else', 'elseif',
      'embed', 'end', 'error', 'false', 'for', 'fun', 'if', 'ifdef',
      'iftype', 'in', 'interface', 'is', 'isnt', 'iso', 'let', 'match',
      'new', 'object', 'primitive', 'recover', 'ref', 'repeat', 'return',
      'struct', 'tag', 'then', 'this', 'trait', 'trn', 'true', 'try',
      'type', 'until', 'use', 'val', 'var', 'where', 'while', 'with',
    ]
    const pony = {
      name: 'pony',
      scopeName: 'source.pony',
      patterns: [
        { name: 'comment.line', match: '//.*' },
        { name: 'comment.block', begin: '/\\*', end: '\\*/' },
        { name: 'string.quoted', begin: '"{3}', end: '"{3}' },
        { name: 'string.quoted', begin: '"', end: '"',
          patterns: [{ match: '\\\\.' }] },
        { name: 'keyword', match: '\\b(' + keywords.join('|') + ')\\b' },
        { name: 'entity.name.type', match: '\\b_?[A-Z]\\w*' },
        { name: 'constant.numeric', match: '\\b[0-9][0-9_]*\\b' },
      ],
    }

    const sourceLines = {
      name: 'Pony source links',
      hooks: {
        postprocessRenderedLine({ codeBlock, lineIndex, renderData }) {
          const start = codeBlock.props.startLineNumber
          if (start) {
            renderData.lineAst.properties.id = 'L-0-' + (start + lineIndex)
          }
        },
      },
    }

    const { url, ...options } = site
    const location = url ? new URL(url) : undefined
    export default defineConfig({
      site: location?.origin,
      base: location?.pathname,
      markdown: { processor: unified({ remarkPlugins: [ponyMarkdown] }) },
      integrations: [starlight({
        ...options,
        expressiveCode: {
          plugins: [pluginLineNumbers(), sourceLines],
          defaultProps: { showLineNumbers: false },
          shiki: { langs: [pony], langAlias: { ebnf: 'text' } },
        },
      })],
    })
    """
