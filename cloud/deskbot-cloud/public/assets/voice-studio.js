(() => {
  const $ = id => document.getElementById('nvs-' + id);
  const api = '/api/admin/voice-gateway/presets';
  const sliders = ['pitch', 'formant', 'low', 'high'];
  const players = [$('raw'), $('processed')];
  let presets = [], catalog, row, history = [], device = '', timer, statusRequest;
  let busy = false, conflict = false, initialized = false, draftBaseline = '';
  let clipUrls = [], previewRequest, previewToken = 0, audioGraph;

  function say(message) { $('notice').textContent = message; }
  function options(element, values) {
    element.replaceChildren(...values.map(([value, label]) => new Option(label, value)));
  }
  function errorMessage(status, code) {
    if (status === 409) return 'Bản nháp đã thay đổi ở phiên khác. Hãy tải lại trước khi lưu.';
    if (status === 429) return 'Đã hết hạn mức preview. Mẫu đã cache vẫn có thể nghe.';
    if (status === 202) return 'Preview đang được xử lý. Thử Tải A/B lại sau.';
    if (status === 401 || status === 403) return 'Cần phiên đăng nhập Admin.';
    if (code === 'invalid_wav') return 'WAV phải là PCM16 mono 24 kHz, tối đa 10 giây.';
    if (status === 503) return 'Dịch vụ đang gián đoạn. Hãy thử lại.';
    return 'Không hoàn thành được thao tác' + (code ? ' (' + code + ')' : '') + '.';
  }
  async function request(path, method = 'GET', payload, signal) {
    const response = await fetch(path, {
      method, signal, cache: 'no-store',
      ...(payload === undefined ? {} : {headers: {'Content-Type':'application/json'}, body:JSON.stringify(payload)}),
    });
    if (!response.ok || response.status === 202) {
      const { error } = await response.json().catch(() => ({}));
      throw Object.assign(new Error(errorMessage(response.status, error)), { status: response.status });
    }
    return response;
  }
  const presetPath = action => api + '/' + encodeURIComponent(row.id) + '/' + action;
  const values = () => ({
    id: $('id').value.trim(), label: $('label').value.trim(), voice: $('voice').value,
    language: $('language').value, persona: $('persona').value, dsp_profile: $('profile').value,
    preview: {pitch: +$('pitch').value, formant: +$('formant').value, eq_low: +$('low').value, eq_high: +$('high').value},
  });
  const dirty = () => JSON.stringify(values()) !== draftBaseline;
  const sameSource = () => row && ['voice','language','persona'].every(key => row.draft[key] === values()[key]);

  function clearAudio() {
    previewToken++;
    previewRequest?.abort();
    for (const player of players) {
      if (player.hasAttribute('src')) {
        player.pause();
        player.removeAttribute('src');
      }
    }
    clipUrls.forEach(url => URL.revokeObjectURL(url));
    clipUrls = [];
  }
  function setSliders(preview) {
    for (const [i, key] of ['pitch','formant','eq_low','eq_high'].entries()) $(sliders[i]).value = preview[key];
    labelSliders();
  }
  function labelSliders() {
    for (const [i, unit] of [' st','×',' dB',' dB'].entries()) {
      const field = sliders[i], value = $(field).value;
      $(field + '-value').value = i === 1 ? unit + value : value + unit;
    }
  }
  function buttons() {
    const savedSource = sameSource() && !conflict;
    $('new').disabled = busy || !catalog;
    $('form').disabled = busy || !catalog;
    $('save').disabled = (!!row && !dirty()) || conflict;
    $('publish').disabled = !row || dirty() || conflict;
    $('rollback').disabled = !row || conflict || !$('history').value || +$('history').value === row.active_revision;
    $('preview').disabled = !savedSource || !row?.draft_has_raw;
    $('upload').disabled = !savedSource || !$('file').files.length;
    $('reload').hidden = !conflict;
    $('sample-state').textContent = savedSource && row.draft_has_raw
      ? 'Đã có PCM nguồn. Tải lại A/B sau khi đổi thiết lập nghe thử.'
      : 'Lưu cấu hình nguồn trước khi nạp WAV PCM16 mono 24 kHz, tối đa 10 giây.';
  }
  function renderList() {
    $('presets').replaceChildren(...presets.map(preset => {
      const button = document.createElement('button');
      button.type = 'button';
      button.setAttribute('aria-pressed', String(preset.id === row?.id));
      button.textContent = preset.label;
      const info = document.createElement('small');
      info.textContent = preset.draft.voice + ' · ' + (preset.active_revision ? 'r' + preset.active_revision : 'Bản nháp');
      button.append(info);
      button.disabled = busy;
      button.onclick = () => choose(preset);
      return button;
    }));
  }
  function renderHistory() {
    options($('history'), [['', 'Chọn revision'], ...history.map(item =>
      [item.revision, 'r' + item.revision + ' · ' + item.config.label + (row.active_revision === item.revision ? ' · Đang publish' : '')])]);
  }
  function profileChoices(useDefault = false) {
    const allowed = $('voice').value === 'Zephyr' && $('language').value === 'vi-VN' &&
      $('persona').value === catalog.personas[0];
    const old = $('profile').value;
    options($('profile'), catalog.profiles.filter(mode => mode === 'bypass' || allowed).map(mode =>
      [mode, mode === 'bypass' ? 'Bypass' : 'Zephyr B · 38 ms / 8 ms']));
    if (!useDefault && [...$('profile').options].some(option => option.value === old)) $('profile').value = old;
    const sad = $('voice').value === 'Sadachbia';
    sliders.forEach(field => { $(field).disabled = sad; });
    if (sad) setSliders({pitch:0, formant:1, eq_low:0, eq_high:0});
  }
  async function choose(preset, discard = false) {
    if (!discard && dirty() && !window.confirm('Bỏ các thay đổi chưa lưu?')) return;
    clearAudio();
    row = preset;
    conflict = false;
    say('');
    $('file').value = '';
    const draft = row?.draft ?? {
      label:'Zephyr B', voice:catalog.voices[0], language:catalog.locales[0],
      persona:catalog.personas[0], dsp_profile:catalog.profiles[0],
    };
    $('id').value = row?.id ?? 'zephyr-b';
    $('id').readOnly = !!row;
    for (const key of ['label','voice','language','persona']) $(key).value = draft[key];
    profileChoices(true);
    $('profile').value = draft.dsp_profile;
    setSliders(draft.preview ?? {
      pitch:draft.dsp_profile === 'bypass' ? 0 : 2,
      formant:draft.dsp_profile === 'bypass' ? 1 : 1.03, eq_low:0, eq_high:0,
    });
    draftBaseline = JSON.stringify(values());
    initialized = true;
    history = [];
    renderHistory();
    renderList();
    buttons();
    if (!preset) return;
    try {
      const data = await (await request(presetPath('revisions'))).json();
      if (row !== preset) return;
      history = data.revisions;
      renderHistory();
      buttons();
    } catch (error) {
      if (row === preset) say(error.message);
    }
  }
  async function loadList(force = false, selectId = row?.id) {
    const data = await (await request(api)).json();
    catalog = data.catalog;
    presets = data.presets;
    if (initialized && !force && (dirty() || conflict || busy)) { renderList(); return; }
    options($('voice'), catalog.voices.map(item => [item,item]));
    options($('language'), catalog.locales.map(item => [item,item]));
    options($('persona'), catalog.personas.map((item,i) => [item,i === 0 ? 'Nemo song ngữ' : 'Nemo tiếng Việt']));
    const preferred = presets.find(preset => preset.draft.dsp_profile === catalog.profiles[0]);
    await choose(presets.find(preset => preset.id === selectId) ?? preferred ?? presets[0] ?? null, true);
  }
  function setAck(text, state = '') {
    $('ack').textContent = text;
    $('ack').dataset.state = state;
  }
  async function loadStatus() {
    statusRequest?.abort();
    if (!device) return;
    const controller = new AbortController();
    statusRequest = controller;
    try {
      const { desired, applied, mode } = await (await request('/api/device/' + encodeURIComponent(device) + '/voice-config/studio', 'GET', undefined, controller.signal)).json();
      if (controller.signal.aborted) return;
      const revision = data => data?.revision ? data.preset_id + ' · r' + data.revision : '—';
      $('desired').textContent = revision(desired);
      $('applied').textContent = revision(applied);
      $('applied').title = applied ? 'DSP thực tế: ' + applied.actual_dsp : '';
      const current = applied?.is_current && applied.snapshot_hash === desired.snapshot_hash;
      if (current && applied.status === 'applied') setAck('Applied', 'applied');
      else if (current && applied.status === 'degraded') setAck('Degraded · ' + applied.actual_dsp, 'degraded');
      else setAck(mode === 'nemo_pilot' ? 'Pending · chờ ACK' : 'Pending · Nemo chưa bật', 'pending');
    } catch (error) {
      if (controller.signal.aborted) return;
      $('desired').textContent = $('applied').textContent = '—';
      setAck(error.status === 404 ? 'Chưa thấy robot' : 'Chưa đọc được ACK');
    }
  }
  async function mutation(action) {
    if (busy) return;
    busy = true;
    clearAudio();
    renderList();
    buttons();
    try {
      const { id, message } = await action();
      await loadList(true, id);
      say(message);
      await loadStatus();
    } catch (error) {
      conflict = error.status === 409;
      say(error.message);
    } finally {
      busy = false;
      renderList();
      buttons();
    }
  }
  $('new').onclick = () => choose(null);
  $('reload').onclick = () => {
    if (window.confirm('Tải lại và bỏ các thay đổi chưa lưu?')) loadList(true).catch(error => say(error.message));
  };
  $('save').onclick = () => {
    const form = values();
    if (!/^[a-z][a-z0-9_-]{1,39}$/.test(form.id) || !form.label) {
      return say('Nhập mã preset hợp lệ và tên preset.');
    }
    mutation(async () => {
      await (row ? request(presetPath('draft'), 'PATCH', {...form, expected_version:row.version})
        : request(api,'POST',form));
      return {id:form.id, message:'Đã lưu bản nháp.'};
    });
  };
  function publish(rollback) {
    const revision = Number($('history').value);
    const action = rollback ? 'Rollback về r' + revision : 'Publish bản nháp';
    if (!window.confirm(action + '? Robot nhận cấu hình ở lần mở phiên sau.')) return;
    mutation(async () => {
      await request(presetPath(rollback ? 'rollback' : 'publish'), 'POST',
        { expected_version:row.version, ...(rollback ? {revision} : {}) });
      return {id:row.id, message:action + ' thành công. Xem ACK ở trạng thái robot.'};
    });
  }
  $('publish').onclick = () => publish(false);
  $('rollback').onclick = () => publish(true);
  $('history').onchange = buttons;
  $('file').onchange = buttons;
  $('upload').onclick = () => {
    const file = $('file').files[0];
    mutation(async () => {
      const response = await fetch(presetPath('draft-raw'), {
        method:'PUT', headers:{'If-Match':String(row.version),'X-Voice-Sample-Version':'admin-wav-v1'}, body:file,
      });
      if (!response.ok) {
        const {error} = await response.json().catch(() => ({}));
        throw Object.assign(new Error(errorMessage(response.status,error)),{status:response.status});
      }
      return {id:row.id, message:'Đã nạp PCM nguồn.'};
    });
  };
  for (const field of ['id','label','voice','language','persona','profile',...sliders]) {
    $(field).oninput = () => {
      if (['voice','language','persona'].includes(field)) profileChoices();
      if (field !== 'label' && field !== 'id') {
        clearAudio();
        if ($('notice').textContent === 'Đang tải A/B từ PCM nguồn…') say('');
      }
      labelSliders();
      buttons();
    };
  }
  function prepareEq(preview) {
    if (!preview.eq_low && !preview.eq_high && !audioGraph) return;
    if (!audioGraph) {
      const ctx = new AudioContext();
      const low = ctx.createBiquadFilter(), high = ctx.createBiquadFilter();
      low.type = 'lowshelf'; low.frequency.value = 250;
      high.type = 'highshelf'; high.frequency.value = 3000;
      const dynamics = ctx.createDynamicsCompressor();
      ctx.createMediaElementSource(players[1]).connect(low).connect(high).connect(dynamics).connect(ctx.destination);
      audioGraph = {ctx,low,high,dynamics};
    }
    audioGraph.low.gain.value = preview.eq_low;
    audioGraph.high.gain.value = preview.eq_high;
    audioGraph.dynamics.threshold.value = -6;
    audioGraph.dynamics.ratio.value = preview.eq_low || preview.eq_high ? 12 : 1;
    return audioGraph.ctx.resume();
  }
  $('preview').onclick = async () => {
    clearAudio();
    const token = previewToken;
    const controller = new AbortController();
    previewRequest = controller;
    const picked = row;
    const adjustment = values().preview;
    const get = (pitch, formant) => request(presetPath('draft-preview'), 'POST',
      {expected_version:picked.version, pitch, formant}, controller.signal).then(response => response.blob());
    say('Đang tải A/B từ PCM nguồn…');
    try {
      await prepareEq(adjustment);
      if (token !== previewToken) return;
      const raw = get(0,1);
      const clips = await Promise.all([raw, adjustment.pitch === 0 && adjustment.formant === 1
        ? raw : get(adjustment.pitch, adjustment.formant)]);
      if (token !== previewToken) return;
      clipUrls = clips.map(clip => URL.createObjectURL(clip));
      players.forEach((player,i) => { player.src = clipUrls[i]; });
      say('A/B sẵn sàng.');
    } catch (error) {
      if (token !== previewToken) return;
      conflict = error.status === 409;
      say(error.message);
      buttons();
    }
  };
  for (const [i, player] of players.entries()) {
    player.onplay = () => {
      const other = players[1-i];
      if (!other.paused) {
        player.currentTime = other.currentTime;
        other.pause();
      }
    };
  }
  window.nemoVoiceStudio = {
    enter(id) {
      if (id !== device) {
        device = id;
        $('device').textContent = device || '—';
        $('desired').textContent = $('applied').textContent = '—';
        setAck('Đang tải');
      }
      if (document.getElementById('appView').classList.contains('hidden')) return;
      if (!id) setAck('Chọn robot');
      loadList().catch(error => say(error.message));
      loadStatus();
      clearInterval(timer);
      if (id) timer = setInterval(loadStatus, 8000);
    },
    leave() {
      clearInterval(timer);
      statusRequest?.abort();
      clearAudio();
      if ($('notice').textContent === 'Đang tải A/B từ PCM nguồn…') say('');
    },
  };
})();
