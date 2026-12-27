const icons = {
  wave:'M2 10v4m4-8v12m4-16v20m4-15v10m4-13v16m4-11v6',
  levels:'M4 19v-5m7 5V9m7 10V4',
  dual:'m3 3 3 1 11 11-2 2L4 6zM13 18l5-5m-1 4 4 4M13 8l5-5h3v3l-5 5M3 21l6-6m-3-2 5 5',
  solo:'m21 3-4 1L6 15l3 3L20 7zM5 13l6 6m-4-2-4 4',
  play:'M5 3Q5 1.5 6.6 2.5L21 11q1.6 1 0 2L6.6 21.5Q5 22.5 5 21Z',
  pause:'M7 4v16M17 4v16',
  headset:'M6 5h12q3 0 3.5 3l1 8c.2 2.2-1.5 3-3.5 3h-1q-1.5 0-3-2l-1-1q-2-2-4 0l-1 1q-1.5 2-3 2H5c-2 0-3.7-.8-3.5-3l1-8Q3 5 6 5zm.5 6h.1m10.8 0h.1',
  help:'M22 12a10 10 0 1 1-20 0 10 10 0 0 1 20 0ZM9 9a3 3 0 1 1 4 2.83q-1 .4-1 1.8M12 17h.01',
  volume:'M3 9h4l5-4v14l-5-4H3zM16 8q4 4 0 8m3-11q6 7 0 14',
  mute:'M3 9h4l5-4v14l-5-4H3zM16 10l5 5m0-5-5 5',
  gear:'M10 2h4l.7 2.4 2.2 1.3 2.5-.6 2 3.5-1.8 1.9v3l1.8 1.9-2 3.5-2.5-.6-2.2 1.3L14 22h-4l-.7-2.4-2.2-1.3-2.5.6-2-3.5 1.8-1.9v-3L2.6 8.6l2-3.5 2.5.6 2.2-1.3ZM15.5 12a3.5 3.5 0 1 1-7 0 3.5 3.5 0 1 1 7 0Z',
  expand:'M3 9V4h5m8 0h5v5m0 6v5h-5m-8 0H3v-5',
  close:'M5 5l14 14M19 5 5 19',
  down:'m6 9 6 6 6-6',right:'m9 5 7 7-7 7',check:'M4 13l5 5L20 6',
  add:'M12 4v16M4 12h16',
}
export function icon(key){
  const weight = key==='pause'||key==='levels'?3.6:key==='play'?0:1.9
  return '<svg aria-hidden="true" width="24" height="24" viewBox="0 0 24 24" fill="'+(key==='play'?'currentColor':'none')+'" stroke="currentColor" stroke-width="'+weight+'" stroke-linecap="round" stroke-linejoin="round"><path d="'+icons[key]+'"/></svg>'
}
document.querySelectorAll('[data-icon]').forEach(el=>el.innerHTML=icon(el.dataset.icon))
