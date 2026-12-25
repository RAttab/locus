/* Offline single-pass C23 / GLSL 450 syntax highlighter for algos/*.html. */
(() => {
  const KW = new Set([
    'struct', 'enum', 'union', 'typedef', 'const', 'static', 'inline', 'constexpr',
    'return', 'if', 'else', 'for', 'while', 'do', 'switch', 'case', 'default',
    'break', 'continue', 'sizeof', 'alignof', 'true', 'false', 'nullptr', 'INFINITY',
    'uniform', 'in', 'out', 'flat', 'layout', 'readonly', 'buffer', 'binding', 'core',
  ]);
  const TY = new Set([
    'void', 'bool', 'char', 'short', 'int', 'long', 'float', 'double', 'size_t',
    'int8_t', 'int16_t', 'int32_t', 'int64_t', 'uint8_t', 'uint16_t', 'uint32_t', 'uint64_t',
    'GLuint', 'GLint', 'GLsizei', 'vec2', 'vec3', 'vec4', 'uvec2', 'uvec4', 'ivec2',
    'sampler2D', 'render_layer', 'vis_seg_arr', 'gpu_quad', 'gpu_wall', 'gpu_light',
  ]);
  const AT = new Set(['static_assert', 'locus_alloc', 'locus_cleanup', 'arr', 'std430', 'binding']);
  const esc = s => s.replace(/[&<>]/g, c => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;' }[c]));
  const rx = /\/\*[\s\S]*?\*\/|\/\/[^\n]*|#[a-zA-Z_]\w*|\[\[[^\]]+\]\]|"(?:\\.|[^"\\])*"|\b(?:0x[0-9a-fA-F]+|\d+(?:\.\d+)?(?:e[+-]?\d+)?[fFuUlL]*)\b|\b[a-zA-Z_]\w*\b/g;

  for (const el of document.querySelectorAll('pre > code')) {
    const src = el.textContent;
    let out = '', last = 0, prevKw = '';
    for (const m of src.matchAll(rx)) {
      const tok = m[0], idx = m.index;
      out += esc(src.slice(last, idx));
      let cls = '';
      if (tok.startsWith('/*') || tok.startsWith('//')) cls = 'tok-cm';
      else if (tok.startsWith('#')) cls = 'tok-pp';
      else if (tok.startsWith('[[')) cls = 'tok-at';
      else if (tok.startsWith('"')) cls = 'tok-st';
      else if (/^\d/.test(tok)) cls = 'tok-nu';
      else if (KW.has(tok)) cls = 'tok-kw';
      else if (TY.has(tok) || prevKw === 'struct' || prevKw === 'enum') cls = 'tok-ty';
      else if (AT.has(tok)) cls = 'tok-at';
      else if (src[idx + tok.length] === '(') cls = 'tok-fn';

      out += cls ? `<span class="${cls}">${esc(tok)}</span>` : esc(tok);
      prevKw = (cls === 'tok-kw') ? tok : '';
      last = idx + tok.length;
    }
    el.innerHTML = out + esc(src.slice(last));
  }
})();
