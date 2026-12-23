import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import {JSDOM} from 'jsdom';

const html=fs.readFileSync(new URL('../public/index.html',import.meta.url),'utf8');
const normalizeGrid=value=>value.replaceAll('0px','0').replace(/\s/g,'');
const studioCss=fs.readFileSync(new URL('../public/assets/studio.css',import.meta.url),'utf8');

// CSS cascade checks only. jsdom does not perform viewport layout: explicitly select
// the project's media rules so desktop/mobile visibility is tested without a browser.
function mediaMatches(query,width,height,coarse) {
  return query.split(',').some(branch=>branch.trim().split(/\s+and\s+/i).every(term=>{
    term=term.trim();
    const size=term.match(/^\((min|max)-(width|height)\s*:\s*(\d+(?:\.\d+)?)px\)$/);
    if(size){const actual=size[2]==='width'?width:height;return size[1]==='min'?actual>=Number(size[3]):actual<=Number(size[3]);}
    if(/^\(pointer\s*:\s*coarse\)$/.test(term))return coarse;
    if(/^\(prefers-reduced-motion\s*:\s*reduce\)$/.test(term))return false;
    throw Error('Unrecognized project media condition: '+term);
  }));
}
function atWidth(t,width,height=844) {
  const dom=new JSDOM(html);t.after(()=>dom.window.close());
  const w=dom.window,d=w.document;
  const extra=d.createElement('style');extra.textContent=studioCss;d.head.append(extra);
  function flatten(rules) {
    return [...rules].map(rule=>rule.type===4
      ? mediaMatches(rule.conditionText || rule.media.mediaText,width,height,width<=1050)?flatten(rule.cssRules):''
      :rule.cssText).join('\n');
  }
  const active=[...d.styleSheets].map(sheet=>flatten(sheet.cssRules)).join('\n');
  d.querySelectorAll('style').forEach(el=>el.remove());
  const selected=d.createElement('style');selected.textContent=active;d.head.append(selected);
  d.body.dataset.page='home';d.getElementById('appView').classList.remove('hidden');
  return {w,d,style:el=>w.getComputedStyle(typeof el==='string'?d.querySelector(el):el)};
}

test('desktop cascade hides mobile-only header controls across both header themes',t=>{
  for(const width of [1051,1150,1366,1440,1586,1920]) {
    const {d,style}=atWidth(t,width);
    for(const page of ['home','ctrl']) {
      d.body.dataset.page=page;
      assert.equal(style('#menuToggle').display,'none',`${width}/${page} menu toggle`);
      assert.equal(style('.drawer-close').display,'none',`${width}/${page} drawer close`);
    }
  }
});

test('all seven mobile panels retain reachable controls and readable form text',t=>{
  for(const [width,height] of [[320,568],[360,800],[390,844],[430,932],[480,900],[667,375],[844,390]]) {
    const {d,style}=atWidth(t,width,height);
    for(const page of ['home','ctrl','sd','music','rtc','mic','pair','voice']) {
      d.body.dataset.page=page;
      const panel=d.getElementById('tab-'+page);
      panel.classList.add('active');
      assert.equal(style(panel).display,'block',`${width}/${page}`);
      for(const button of panel.querySelectorAll('button')) {
        assert.ok(parseFloat(style(button).minHeight)>=44,`${width}/${page} small target: ${button.id||button.textContent.trim()}`);
      }
      for(const input of panel.querySelectorAll('input:not([type=checkbox]):not([type=hidden]):not([type=file]),select')) {
        assert.ok(parseFloat(style(input).fontSize)>=16,`${width}/${page} small form text: ${input.id}`);
        assert.ok(parseFloat(style(input).minHeight)>=44,`${width}/${page} small form target: ${input.id}`);
      }
      panel.classList.remove('active');
    }
    for(const selector of ['#menuToggle','.drawer-close','.device-switch button','.login-wrap button']) {
      assert.ok(parseFloat(style(selector).minHeight)>=44,`${width} ${selector}`);
    }
  }
});

test('mobile components shrink and wrap long content without hiding page overflow',t=>{
  for(const width of [320,360,390,430,480,760]) {
    const {d,style}=atWidth(t,width);
    const longName='Deskbot_'.repeat(35)+'.ogg';
    d.getElementById('trackList').innerHTML=`<div class="item"><div class="track-info"><b>${longName}</b></div><button>Phát</button></div>`;
    const queue=d.createElement('div');queue.className='upload-queue';
    queue.innerHTML=`<div class="upload-job"><button class="upload-job-name">${longName}</button><small>music/${longName}</small><button class="job-remove" aria-label="Xóa khỏi hàng đợi">×</button></div>`;
    d.getElementById('tab-sd').append(queue);
    assert.equal(parseFloat(style('.track-info').minWidth),0);
    assert.equal(style('.track-info').overflowWrap,'anywhere');
    assert.equal(style('.upload-job-name').whiteSpace,'normal');
    assert.equal(style('.upload-job-name').overflowWrap,'anywhere');
    assert.equal(style('.job-remove').minWidth,'44px');
    assert.equal(style('.job-remove').minHeight,'44px');
    assert.ok(parseFloat(style('.upload-job').paddingRight)>=58);
    assert.equal(parseFloat(style('.volume-control input[type=range]').minWidth),0);
    assert.equal(parseFloat(style('.transport-controls>button:first-child').paddingInline),0);
    assert.equal(parseFloat(style('.transport-controls>button:nth-child(3)').paddingInline),0);
    assert.equal(parseFloat(style('#musicPlayPause').minWidth),0);
    assert.equal(style('#musicPlayPause').whiteSpace,'normal');
    assert.equal(style('.endpoint-block dd').display,'grid');
    assert.equal(style('.endpoint-block dd').overflowWrap,'anywhere');
    assert.equal(style('.about-deskbot .phone-frame').transform,'none');
    assert.equal(style('.about-deskbot .photo-grid').overflowX,'auto');
    assert.equal(style('.about-deskbot .photo-grid').maxWidth,'100%');
    assert.equal(style('.log-toolbar').display,'grid');
    assert.equal(parseFloat(style('.log-card #logBox').minHeight),0);
    for(const selector of ['body','html'])assert.notEqual(style(selector).overflowX,'hidden');
    for(const id of ['micCfgDigGain','micCfgGateDb','micCfgSpkVol']) {
      const range=d.getElementById(id),row=range.parentElement;
      assert.ok(row.classList.contains('mic-range-row'));
      assert.equal(style(row).display,'grid');
      assert.equal(normalizeGrid(style(row).gridTemplateColumns),'minmax(0,1fr)88px');
      assert.equal(parseFloat(style(range).minWidth),0);
      assert.equal(normalizeGrid(style(row.querySelector('label')).gridColumn),'1/-1');
    }
    if(width<=480) {
      assert.equal(normalizeGrid(style('.scenario-grid').gridTemplateColumns),'minmax(0,1fr)');
      assert.equal(normalizeGrid(style('.alarm-grid').gridTemplateColumns),'minmax(0,1fr)');
      assert.equal(normalizeGrid(style('.theme-swatches').gridTemplateColumns),'repeat(2,minmax(0,1fr))');
    }
  }
});

test('short mobile landscape frees viewport space while portrait keeps sticky navigation',t=>{
  for(const [width,height,position] of [[390,844,'sticky'],[844,390,'relative'],[667,375,'relative'],[1366,450,'sticky']]) {
    const {style}=atWidth(t,width,height);
    assert.equal(style('.app-header').position,position,`${width}x${height}`);
  }
});

test('mobile cascade retains a horizontal menu control and an off-canvas drawer',t=>{
  for(const width of [320,390,768,1024,1050]) {
    const {d,style}=atWidth(t,width);
    assert.match(style('#menuToggle').display,/^(inline-)?flex$/,String(width));
    assert.match(style('.drawer-close').display,/^(inline-)?flex$/,String(width));
    assert.equal(style('.sidebar').position,'fixed');
    assert.equal(style('.sidebar').transform,'translateX(100%)');
    d.getElementById('sidebar').classList.add('open');
    assert.match(style('.sidebar').transform,/^translateX\(0(?:px)?\)$/);
    assert.equal(style('.tabs').flexDirection,'column');
  }
});

test('buttons keep icon and label in one flex row without changing card or swatch layouts',t=>{
  for(const width of [390,768,1024,1366,1586]) {
    const {d,style}=atWidth(t,width);
    const quick=d.getElementById('quickMusicBtn');
    // A text node does not count for :only-child; this is the exact regression shape.
    quick.innerHTML='<svg class="icon" aria-hidden="true"><use href="#icon-play"/></svg>Phát / Tiếp tục';
    assert.equal(quick.matches('button:has(>.icon:only-child)'),true);
    const article=d.createElement('article');article.className='scenario-card';
    article.innerHTML='<div class="scenario-info"><div class="eyebrow scenario-category tone-play">Lễ hội</div><div class="scenario-bottom"><span class="meta">4 biến thể · 12 giây</span><button><svg class="icon" aria-hidden="true"><use href="#icon-play"/></svg>Phát kịch bản</button></div></div>';
    d.getElementById('featuredScenarios').append(article);
    for(const selector of ['.hero-actions .pri','.hero-actions .glass','.command-heading button','#quickMusicBtn','#reloadScenarios','.section-action button','.scenario-bottom button']) {
      assert.match(style(selector).display,/^(inline-)?flex$/,`${width} ${selector}`);
      assert.equal(style(selector).flexDirection,'row',`${width} ${selector}`);
      assert.equal(style(selector).alignItems,'center',`${width} ${selector}`);
    }
    assert.equal(style('.quick-grid>div').display,'grid');
    assert.ok(parseFloat(style('#scenCategory').minHeight)>=44);
    assert.ok(parseFloat(style('#reloadScenarios').minHeight)>=44);
    assert.equal(style('.scenario-category').alignSelf,'flex-start');
    assert.equal(style('.utility-card').flexDirection,'column');
    const swatch=d.createElement('button');swatch.className='theme-swatch';d.body.append(swatch);
    assert.equal(style(swatch).flexDirection,'column');
  }
});
