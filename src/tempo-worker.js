import {analyzeTempo} from './tempo.js'

// Beat analysis takes a few seconds on a headset. Keep it off the render thread.
onmessage=({data:{channels,...info}})=>{
  postMessage(analyzeTempo({...info,numberOfChannels:channels.length,getChannelData:c=>channels[c]}))
}
