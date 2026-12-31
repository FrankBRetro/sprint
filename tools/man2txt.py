#!/usr/bin/env python3
"""man2txt.py PAGE.html: the manual as a text that any Atari can show: ASCII, 77 columns, no pictures"""
import sys, re, html, textwrap
from html.parser import HTMLParser
W = 77
KEYS = {'‘': "'", '’': "'", '“': '"', '”': '"', '…': '...', '×': 'x', '·': '-', '–': '-', '—': '-', '↑': 'Up', '↓': 'Down', '←': 'Left', '→': 'Right', '©': '(C)', '½': '1/2', '\xa0': ' ', '⇧': 'Shift ', '⌘': 'Command'}
def plain(s): return ''.join(KEYS.get(c, c if ord(c) < 127 else '?') for c in s)
class P(HTMLParser):
    def __init__(self):
        super().__init__(); self.out = []; self.t = ''; self.skip = 0; self.pre = False; self.row = None; self.rows = []; self.li = 0
    def text(self): t = re.sub(r'\s+', ' ', self.t).strip(); self.t = ''; return plain(t)
    def para(self, s, first='', rest=''):
        if s: self.out += textwrap.wrap(s, W, initial_indent=first, subsequent_indent=rest, break_long_words=False, break_on_hyphens=False)
    def gap(self):
        if self.out and self.out[-1]: self.out.append('')
    def handle_starttag(self, n, a):
        a = dict(a)
        if n in ('head', 'figure') or n == 'div' and a.get('class') in ('cover', 'toc'): self.skip += 1; self.end = getattr(self, 'end', []) + [n]; return
        if self.skip:
            if n == self.end[-1]: self.end.append(n); self.skip += 1
            return
        if n in ('h1', 'h2', 'p', 'ul', 'ol', 'table', 'div', 'pre'):
            self.flush(); self.gap(); self.pre = n == 'pre'
        elif n == 'li': self.flush()
        elif n == 'tr': self.row = []
        elif n in ('td', 'th'): self.t = ''
    def flush(self):
        if self.t.strip(): self.para(self.text())
        self.t = ''
    def handle_endtag(self, n):
        if self.skip:
            if n == self.end[-1]: self.end.pop(); self.skip -= 1
            return
        if n == 'h1': t = self.text(); self.out += ['', '=' * W, t, '=' * W, '']
        elif n == 'h2': t = self.text(); self.out += [t, '-' * len(t)]
        elif n == 'pre': self.out += ['    ' + plain(l) for l in self.t.strip('\n').split('\n')]; self.t = ''; self.pre = False; self.gap()
        elif n in ('p', 'div'): self.para(self.text()); self.gap()
        elif n == 'li': self.para(self.text(), ' - ', '   ')
        elif n in ('td', 'th'): self.row.append(self.text())
        elif n == 'tr': self.rows.append(self.row)
        elif n == 'table': self.table(); self.rows = []; self.gap()
        elif n in ('ul', 'ol'): self.gap()
    def handle_data(self, d):
        if not self.skip: self.t += d
    def table(self):
        n = max(map(len, self.rows)); size = []
        for i in range(n - 1): size.append(min(28 if n == 2 else 22, max(len(r[i]) for r in self.rows if len(r) > i)))
        left = sum(size) + 2 * (n - 1) + 1
        for k, r in enumerate(self.rows):
            r += [''] * (n - len(r)); cells = [textwrap.wrap(c, w, break_on_hyphens=False) or [''] for c, w in zip(r, size + [W - left])]
            for j in range(max(map(len, cells))):
                self.out.append((' ' + '  '.join((c[j] if j < len(c) else '').ljust(w) for c, w in zip(cells, size + [0]))).rstrip())
            if not k and len(self.rows) > 1 and 'th' in self.head: self.out.append(' ' + '-' * (W - 1))
    head = 'th'
def text(page):
    p = P(); s = open(page, encoding='utf-8').read(); p.feed(s); p.flush()
    out = re.sub(r'\n{3,}', '\n\n', '\n'.join(p.out)).strip('\n').split('\n')
    if '?' in ''.join(c for c in plain(html.unescape(re.sub('<[^>]*>', '', s))) if c == '?') and re.search('[^\x00-\x7f]', ''.join(c for c in html.unescape(re.sub('<[^>]*>', '', s)) if c not in KEYS)): sys.exit('man2txt: a sign that is not known: ' + repr(set(c for c in html.unescape(re.sub('<[^>]*>', '', s)) if ord(c) > 126 and c not in KEYS)))
    return out
if __name__ == '__main__': print('\n'.join(text(sys.argv[1])))
