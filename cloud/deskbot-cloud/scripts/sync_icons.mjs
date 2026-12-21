import fs from 'node:fs';
import { Script } from 'node:vm';
const root=new URL('../',import.meta.url);
const names=['refresh-cw','upload','download','play','pause','square','skip-back','skip-forward','arrow-up-right','arrow-right','arrow-left','menu','x','music','folder','file','image','trash-2','plus','copy','check','volume-2','shuffle','repeat-1','clock-3','alarm-clock','search','settings-2','activity','circle-alert','battery','chevron-right','chevron-down','pencil','circle-help'];
const symbols=names.map(name=>{
 const source=fs.readFileSync(new URL(`node_modules/lucide-static/icons/${name}.svg`,root),'utf8');
 const body=source.slice(source.indexOf('>',source.indexOf('<svg'))+1,source.lastIndexOf('</svg>'));
 return `<symbol id="icon-${name}" viewBox="0 0 24 24">${body}</symbol>`;
}).join('\n');
const sprite=`<!-- ICON-SPRITE:START -->\n<svg xmlns="http://www.w3.org/2000/svg" class="icon-sprite" aria-hidden="true"><defs>${symbols}</defs></svg>\n<!-- ICON-SPRITE:END -->`;
const path=new URL('public/index.html',root);
let html=fs.readFileSync(path,'utf8');
if (!html.includes('<!-- ICON-SPRITE:START -->')) throw Error('Missing icon sprite marker');
html=html.replace(/<!-- ICON-SPRITE:START -->[\s\S]*?<!-- ICON-SPRITE:END -->/,sprite);
fs.writeFileSync(path,html);
fs.copyFileSync(new URL('node_modules/lucide-static/LICENSE',root),new URL('public/assets/lucide-LICENSE.txt',root));
new Script(fs.readFileSync(new URL('public/assets/studio.js',root),'utf8'),{filename:'studio.js'});
console.log(`Synced ${names.length} Lucide icons and checked Studio script`);
