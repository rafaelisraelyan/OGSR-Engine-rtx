const fs=require("fs"),vm=require("vm"),assert=require("assert");
const html=fs.readFileSync("Watch.html","utf8");
const movies=new Set();
const store={},file=p=>{assert(!p.includes('..'));assert(fs.existsSync(p),p)};
function refs(t){for(const m of t.matchAll(/(?:src|href)="([^"]+)"/g))file(m[1])}
const buttons=['side','sparse','storms'].map(key=>({dataset:{key},setAttribute(){}}));
const document={getElementById(id){assert(html.includes('id="'+id+'"'));return store[id]??={style:{},value:id=="variant"?"r18":id=="candidate"?"q3b":"50",appendChild(box){refs(box.innerHTML);for(const m of box.innerHTML.matchAll(/(?:src|href)="([^"]+)"/g))movies.add(m[1])}}},createElement(){return {}},querySelectorAll(){return buttons}};
vm.runInNewContext(html.match(/<script>([\s\S]+?)<\/script>/)[1],{document});
for(const v of ['r18','p7match'])for(const q of ['q2hd','q3b'])for(const b of buttons){
 store.variant.value=v;store.candidate.value=q;b.onclick();
 for(const id of ['left','right','cropA','cropB'])file(store[id].src);
 for(const id of ['openA','openB'])file(store[id].href);
 assert(store.left.src.includes(v+b.dataset.key));assert(store.right.src.includes(q+b.dataset.key));
}
for(const v of [0,20,50,100]){store.mix.value=v;store.mix.oninput();assert.strictEqual(store.divider.style.left,v+'%')}
refs(html.split("<script>")[0]);assert.strictEqual(movies.size,24);console.log("12 comparisons, both crops, movies, links and control events OK");
