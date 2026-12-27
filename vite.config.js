import { defineConfig } from 'vite'
import { readdir, stat } from 'node:fs/promises'
import { createReadStream } from 'node:fs'
import { spawn } from 'node:child_process'
import path from 'node:path'
import { fileURLToPath } from 'node:url'

// Expose only audio files on the local test server. Do not bundle a user's
// library with a distributable build or require a manifest for new tracks.
const root = fileURLToPath(new URL('./og_sounds',import.meta.url))
const formats = {mp3:'mpeg',m4a:'mp4',mp4:'mp4',aac:'aac',wav:'wav',flac:'flac',ogg:'ogg',opus:'ogg',webm:'webm'}

function library(server) {
  server.middlewares.use('/__tracks',async (req,res) => {
    try {
      const files = (await readdir(root,{withFileTypes:true}).catch(()=>[]))
        .filter(f=>f.isFile() && Object.hasOwn(formats,path.extname(f.name).slice(1).toLowerCase()))
      const [file,query]=req.url.slice(1).split('?')
      const name = decodeURIComponent(file)
      res.setHeader('Cache-Control','no-store')
      if(!name) {
        const list=await Promise.all(files.map(async ({name})=>{
          const {size,mtimeMs}=await stat(path.join(root,name))
          return {name,size,mtimeMs}
        }))
        res.setHeader('Content-Type','application/json')
        res.end(JSON.stringify(list.sort((a,b)=>a.mtimeMs-b.mtimeMs)))
      } else if(files.some(f=>f.name===name)) {
        console.info('[Jigga] Serving local track'+(query==='compat'?' in MP3 compatibility mode':''))
        if(query==='compat'){
          // Some headset browsers cannot decode AAC. Use the local FFmpeg
          // installation if available, without writing to the user's library.
          const encoder=spawn('ffmpeg',['-nostdin','-v','error','-protocol_whitelist','file,pipe',
            '-i',path.join(root,name),'-map','0:a:0','-f','mp3','-b:a','192k','pipe:1'],
            {windowsHide:true,stdio:['ignore','pipe','ignore']})
          encoder.on('error',()=>res.destroy())
          res.on('close',()=>encoder.kill())
          res.setHeader('Content-Type','audio/mpeg')
          encoder.stdout.pipe(res)
        }else{
          res.setHeader('Content-Type','audio/'+formats[path.extname(name).slice(1).toLowerCase()])
          createReadStream(path.join(root,name)).on('error',()=>res.destroy()).pipe(res)
        }
      } else {
        res.writeHead(404).end()
      }
    } catch {res.writeHead(400).end()}
  })
}

export default defineConfig({
  base:'./',
  plugins:[{name:'local-audio',configureServer:library,configurePreviewServer:library}],
  server:{watch:{ignored:['**/og_sounds/**','**/artifacts/**']}},
  build:{chunkSizeWarningLimit:700},
})
