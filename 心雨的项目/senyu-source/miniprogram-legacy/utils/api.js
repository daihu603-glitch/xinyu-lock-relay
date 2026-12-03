const base=getApp().globalData.api;const req=(path,method='GET',data)=>new Promise((resolve,reject)=>wx.request({url:base+path,method,data,header:{'content-type':'application/json'},success:r=>r.statusCode<300?resolve(r.data):reject(r.data),fail:reject}));
const getData=()=>req('/api/data');const save=(type,data)=>req('/api/data','POST',{type,data});
const upload=filePath=>new Promise((resolve,reject)=>wx.uploadFile({url:base+'/api/photos',filePath,name:'file',success:r=>{try{const d=JSON.parse(r.data);d.url?resolve(d.url):reject(d)}catch{reject({error:'上传响应格式错误'})}},fail:reject}));
module.exports={getData,save,upload,base};
