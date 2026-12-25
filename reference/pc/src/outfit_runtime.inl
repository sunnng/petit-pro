// Local-player outfit replacement. Everything here runs on the Unity window
// thread through the same dynamic metadata bindings as the other features.
// Only native copies (ids/names/status) cross to the render thread.
struct OutfitBindings {
    bool initialized{}, ready{}, faulted{};
    Ptr dressup{}, putOn{}, takeOff{}, getAllCloth{};
    Ptr avatar{}, isClothOn{};
    // Hair style / eyes style live outside the cloth system: they are appearance
    // attributes applied through Dressup.EquipStyle.
    Ptr equipStyle{}, getEquippedAppearance{}, getAppearanceAttrib{};
    int hairStyleAttrib{-1}, eyesStyleAttrib{-1};
    Ptr stringClass{};
    size_t stringLength{}, stringChars{};
    bool catalogResolved{};
    Ptr excelManager{}, databaseField{};
    Ptr excelDatabase{}, outfitTableProperty{};
    Ptr ensureLoaded{};
    size_t databaseSize{}, databaseTableOffset{};
    Ptr tableClass{}, rowsLength{}, rows{}, rowsByKey{};
    Ptr rowClass{}, rowId{}, rowName{}, rowSetId{};
    Ptr rowIdCfg{}, idCfgClass{}, idCfgName{};
    // Owned-suit fallback source (entity/module based, no Excel table needed).
    Ptr suitManager{}, getSuitList{}, suitDataClass{};
    size_t suitOutfitIdsOffset{}, suitIdOffset{};
    bool ownedResolved{};
    // GetTable(Type) fallback for the id->name table when _database is empty.
    Ptr typeClass{}, getTypeFromHandle{}, runtimeHandleClass{}, getTable{};
    size_t runtimeHandleValueOffset{};
    bool typeTableResolved{};
    std::string error, catalogError;
} outfitApi;

struct OutfitCatalogBuild {
    bool requested{}, started{}, done{}, failed{}, ownedTried{};
    unsigned attempts{};
    uint32_t total{}, scanned{};
    std::vector<OutfitEntry> entries;
    std::unordered_set<uint32_t> seen;
    ULONGLONG retryAt{};
} outfitBuild;

struct OutfitPlayerState {
    uint64_t guid{};
    uint32_t serial{};
    bool captured{}, applied{};
    uint32_t appliedId{};
    std::vector<uint32_t> original, worn;
    uint32_t originalHairStyle{}, originalEyesStyle{};
    uint32_t liveHair{}, liveEyes{};
    bool stylesCaptured{};
    std::string message{"Waiting for the local player"};
    ULONGLONG nextRefresh{};
} outfitPlayer;

// List<T>/SZ array layout in this IL2CPP build. The list object is produced by
// the game; we never create or mutate managed collections.
constexpr size_t OutfitListItemsOffset=0x10;
constexpr size_t OutfitListSizeOffset=0x18;
constexpr size_t OutfitArrayLengthOffset=0x18;
constexpr size_t OutfitArrayDataOffset=0x20;

bool OutfitReadable(Ptr address) {
    if(!address) return false;
    MEMORY_BASIC_INFORMATION info{};
    return VirtualQuery(address,&info,sizeof(info))==sizeof(info)&&info.State==MEM_COMMIT&&
        !(info.Protect&(PAGE_GUARD|PAGE_NOACCESS));
}

// IL2CPP may trap (breakpoint) instead of faulting on invalid invoke state; a
// disabled feature is safer than a crashed game process.
inline bool OutfitIsFatal(unsigned long code) {
    return code==EXCEPTION_ACCESS_VIOLATION||code==EXCEPTION_ILLEGAL_INSTRUCTION||
        code==EXCEPTION_BREAKPOINT||code==EXCEPTION_INT_DIVIDE_BY_ZERO;
}

void OutfitSignature(Ptr method,bool isStatic,const char* result,
    std::initializer_list<const char*> args) {
    uint32_t impl{};
    if(!method||api.paramCount(method)!=args.size()||api.generic(method)||
       strcmp(api.typeName(api.returnType(method)),result)||bool(api.methodFlags(method,&impl)&0x10)!=isStatic)
        throw std::runtime_error("Outfit method signature mismatch");
    unsigned index{};
    for(auto type:args) if(strcmp(api.typeName(api.param(method,index++)),type))
        throw std::runtime_error("Outfit parameter signature mismatch");
}

Ptr OutfitStaticField(Ptr cls,const char* name,const char* type) {
    dynamic_binding::Unique<Ptr> found;
    Ptr iterator{};
    while(Ptr field=api.fields(cls,&iterator)) {
        if(strcmp(api.fieldName(field),name)) continue;
        if(type&&strcmp(api.typeName(api.fieldType(field)),type))
            throw std::runtime_error(std::string("Outfit field type mismatch: ")+name);
        found.Add(field);
    }
    if(found.Get()) return found.Get();
    throw std::runtime_error(std::string(found.ambiguous?"Ambiguous field: ":"Field missing: ")+name);
}

// Class names are unique in this build; namespaces still distinguish nested
// metadata. The anchor avoids selecting an unrelated same-named type.
Ptr OutfitClass(Ptr image,const char* name,const char* anchor,bool anchorIsField=false) {
    dynamic_binding::Unique<Ptr> match;
    for(size_t i=0;i<api.classCount(image);++i) {
        Ptr cls=api.classAt(image,i);
        if(strcmp(api.className(cls),name)) continue;
        bool anchored=false; Ptr iterator{};
        if(anchorIsField) {
            while(Ptr field=api.fields(cls,&iterator))
                if(!strcmp(api.fieldName(field),anchor)) { anchored=true; break; }
        } else {
            while(Ptr method=api.methods(cls,&iterator))
                if(!strcmp(api.methodName(method),anchor)) { anchored=true; break; }
        }
        if(anchored) match.Add(cls);
    }
    if(match.Get()) return match.Get();
    throw std::runtime_error(std::string(match.ambiguous?"Ambiguous outfit class: ":"Outfit class missing: ")+name);
}

std::string OutfitString(Ptr value) {
    if(!value||api.objectClass(value)!=outfitApi.stringClass) return {};
    int length{};
    memcpy(&length,static_cast<unsigned char*>(value)+outfitApi.stringLength,4);
    if(length<=0||length>160) return {};
    wchar_t chars[160]{};
    memcpy(chars,static_cast<unsigned char*>(value)+outfitApi.stringChars,
        static_cast<size_t>(length)*sizeof(wchar_t));
    if(chars[length-1]>=0xD800&&chars[length-1]<=0xDBFF) --length;
    for(int i=0;i<length;++i) if(chars[i]<32||chars[i]==127) chars[i]=L' ';
    return DisplayUtf8(chars,length);
}

bool OutfitRowDisplayName(Ptr row,std::string& name) {
    name.clear();
    Ptr text{};
    if(!TryInvokeObject(outfitApi.rowName,row,nullptr,text)) return false;
    name=OutfitString(text);
    if(OutfitNameLooksInternal(name)&&outfitApi.rowIdCfg&&outfitApi.idCfgName) {
        Ptr cfgBoxed{};
        if(TryInvokeObject(outfitApi.rowIdCfg,row,nullptr,cfgBoxed)&&cfgBoxed) {
            Ptr cfg=api.unbox(cfgBoxed);
            Ptr cfgText{};
            if(cfg&&TryInvokeObject(outfitApi.idCfgName,cfg,nullptr,cfgText)) {
                std::string localized=OutfitString(cfgText);
                if(!localized.empty()) name=std::move(localized);
            }
        }
    }
    return !name.empty();
}

bool OutfitReadList(Ptr list,std::vector<uint32_t>& result,size_t limit) {
    result.clear();
    if(!list) return false;
    Ptr cls=api.objectClass(list);
    const char* name=cls?api.className(cls):nullptr;
    const char* namespaze=cls?api.classNamespace(cls):nullptr;
    if(!name||!namespaze||strcmp(name,"List`1")||strcmp(namespaze,"System.Collections.Generic")) return false;
    auto* object=static_cast<unsigned char*>(list);
    Ptr items{};
    int32_t size{};
    memcpy(&items,object+OutfitListItemsOffset,sizeof(items));
    memcpy(&size,object+OutfitListSizeOffset,sizeof(size));
    if(size<0||static_cast<size_t>(size)>limit) return false;
    if(!size) return true;
    if(!OutfitReadable(items)) return false;
    int64_t capacity{};
    memcpy(&capacity,static_cast<unsigned char*>(items)+OutfitArrayLengthOffset,sizeof(capacity));
    if(capacity<size||capacity>static_cast<int64_t>(limit)) return false;
    auto* data=static_cast<unsigned char*>(items)+OutfitArrayDataOffset;
    if(!OutfitReadable(data)) return false;
    result.reserve(static_cast<size_t>(size));
    for(int32_t i=0;i<size;++i) {
        uint32_t value{};
        memcpy(&value,data+static_cast<size_t>(i)*sizeof(value),sizeof(value));
        result.push_back(value);
    }
    return true;
}

bool OutfitReadWorn(const std::array<unsigned char,16>& entity,
    std::vector<uint32_t>& result) {
    result.clear();
    if(outfitApi.getAllCloth) {
        Ptr args[]={const_cast<unsigned char*>(entity.data())};
        Ptr list{};
        if(TryInvokeObject(outfitApi.getAllCloth,nullptr,args,list)&&list) {
            if(OutfitReadList(list,result,64)) return true;
        }
        result.clear();
    }
    return false;
}

void OutfitPublishRuntime() {
    outfits.SetRuntime(outfitApi.initialized,
        outfitApi.initialized&&outfitApi.ready&&!outfitApi.faulted,outfitApi.faulted,
        outfitPlayer.applied,outfitPlayer.appliedId,outfitPlayer.captured,
        outfitPlayer.worn,outfitPlayer.liveHair,outfitPlayer.liveEyes,outfitPlayer.message,GetTickCount64());
}

void OutfitResetPlayer(uint64_t guid,uint32_t serial) {
    outfitPlayer.guid=guid;
    outfitPlayer.serial=serial;
    outfitPlayer.captured=false;
    outfitPlayer.applied=false;
    outfitPlayer.appliedId=0;
    outfitPlayer.original.clear();
    outfitPlayer.worn.clear();
    outfitPlayer.originalHairStyle=0;
    outfitPlayer.originalEyesStyle=0;
    outfitPlayer.liveHair=0;
    outfitPlayer.liveEyes=0;
    outfitPlayer.stylesCaptured=false;
    outfitPlayer.nextRefresh=0;
    outfitPlayer.message="Player session changed; outfit state reset";
    OutfitPublishRuntime();
}

void EnsureOutfitFieldApis() {
    if(!api.fieldStaticGetValue) {
        api.fieldStaticGetValue=reinterpret_cast<decltype(api.fieldStaticGetValue)>(
            table.find("il2cpp_field_static_get_value"));
        if(!Executable(reinterpret_cast<Ptr>(api.fieldStaticGetValue))) api.fieldStaticGetValue=nullptr;
    }
    if(!api.classGetType) {
        api.classGetType=reinterpret_cast<decltype(api.classGetType)>(
            table.find("il2cpp_class_get_type"));
        if(!Executable(reinterpret_cast<Ptr>(api.classGetType))) api.classGetType=nullptr;
    }
    if(!api.fieldStaticGetValue) Log("[OUTFIT] Static field reader API unavailable");
}

void InitOutfitStyleBindings(Ptr game) {
    outfitApi.equipStyle=nullptr;
    outfitApi.getEquippedAppearance=nullptr;
    outfitApi.hairStyleAttrib=4;  // declaration order fallback
    outfitApi.eyesStyleAttrib=5;
    try {
        constexpr const char* entity="miHoYo.HYG.Entities.Entity";
        Ptr dressup=OutfitClass(game,"Dressup","EquipStyle");
        outfitApi.equipStyle=Method(dressup,"EquipStyle","System.Void",{entity,"System.UInt32","System.Boolean"});
        OutfitSignature(outfitApi.equipStyle,true,"System.Void",{entity,"System.UInt32","System.Boolean"});
        outfitApi.getEquippedAppearance=Method(dressup,"GetPlayerEquipedAppearanceID","System.UInt32",
            {"Proto.AppearanceAttribType"});
        OutfitSignature(outfitApi.getEquippedAppearance,true,"System.UInt32",{"Proto.AppearanceAttribType"});
        // Maps a style id back to its attribute, so applied styles can be tracked
        // even when the game's equipped-appearance record does not follow them.
        outfitApi.getAppearanceAttrib=Method(dressup,"GetAppearanceAttribType","Proto.AppearanceAttribType",
            {"System.UInt32"});
        try {
            Ptr common=FindImage("Assembly-Common.dll");
            Ptr attrib=common?FindClass(common,"Proto","AppearanceAttribType"):nullptr;
            if(attrib&&collectApi.staticGet&&collectApi.fieldFlags&&collectApi.fieldType) {
                int hair=-1,eyes=-1;
                auto readAttrib=[&](const char* name,int& out) {
                    Ptr cursor{}; int value{};
                    while(Ptr f=api.fields(attrib,&cursor)) {
                        if(strcmp(api.fieldName(f),name)) continue;
                        if(!(collectApi.fieldFlags(f)&0x40)) return;
                        collectApi.staticGet(f,&value); out=value; return;
                    }
                };
                readAttrib("HairStyle",hair);
                readAttrib("EyesStyle",eyes);
                if(hair>=0) outfitApi.hairStyleAttrib=hair;
                if(eyes>=0) outfitApi.eyesStyleAttrib=eyes;
                Log("[OUTFIT] Style attrib from metadata: hair=%d eyes=%d",hair,eyes);
            } else {
                Log("[OUTFIT] Style attrib from fallback defaults: hair=%d eyes=%d",
                    outfitApi.hairStyleAttrib,outfitApi.eyesStyleAttrib);
            }
        } catch(const std::exception&) {}
        Log("[OUTFIT] Style support bound: hair attrib=%d eyes attrib=%d",
            outfitApi.hairStyleAttrib,outfitApi.eyesStyleAttrib);
    } catch(const std::exception& e) {
        // Optional: cloth dressing still works without the style helpers.
        outfitApi.equipStyle=nullptr;
        outfitApi.getEquippedAppearance=nullptr;
        Log("[OUTFIT] Optional style helpers unavailable: %s",e.what());
    }
}

void InitOutfits(Ptr game) {
    outfitApi.initialized=true;
    outfitApi.faulted=false;
    outfitApi.ready=false;
    EnsureOutfitFieldApis();
    try {
        constexpr const char* entity="miHoYo.HYG.Entities.Entity";
        Ptr dressup=OutfitClass(game,"Dressup","PutOnCloth");
        outfitApi.putOn=Method(dressup,"PutOnCloth","System.Void",
            {entity,"System.UInt32","System.Boolean","System.Boolean"});
        outfitApi.takeOff=Method(dressup,"TakeOffCloth","System.Void",
            {entity,"System.UInt32","System.Boolean","System.Boolean"});
        outfitApi.getAllCloth=Method(dressup,"GetAllClothIdList",
            "System.Collections.Generic.List<System.UInt32>",{entity});
        OutfitSignature(outfitApi.putOn,true,"System.Void",
            {entity,"System.UInt32","System.Boolean","System.Boolean"});
        OutfitSignature(outfitApi.takeOff,true,"System.Void",
            {entity,"System.UInt32","System.Boolean","System.Boolean"});
        OutfitSignature(outfitApi.getAllCloth,true,
            "System.Collections.Generic.List<System.UInt32>",{entity});
        try {
            Ptr avatar=OutfitClass(game,"Avatar","IsClothOn");
            try {
                outfitApi.isClothOn=Method(avatar,"IsClothOn","System.Boolean",
                    {entity,"System.UInt32"});
                OutfitSignature(outfitApi.isClothOn,true,"System.Boolean",{entity,"System.UInt32"});
            } catch(const std::exception& e) {
                outfitApi.isClothOn=nullptr;
                Log("[OUTFIT] Optional IsClothOn unavailable: %s",e.what());
            }
        } catch(const std::exception& e) {
            // Optional confirmation helper; local apply still works without it.
            outfitApi.isClothOn=nullptr;
            Log("[OUTFIT] Optional Avatar helper unavailable: %s",e.what());
        }
        Ptr mscorlib=FindImage("mscorlib.dll");
        if(!mscorlib) throw std::runtime_error("Outfit: mscorlib missing");
        outfitApi.stringClass=FindClass(mscorlib,"System","String");
        Ptr fields{};
        while(Ptr field=api.fields(outfitApi.stringClass,&fields)) {
            const char* name=api.fieldName(field);
            if(!strcmp(name,"_stringLength")) outfitApi.stringLength=api.fieldOffset(field);
            if(!strcmp(name,"_firstChar")) outfitApi.stringChars=api.fieldOffset(field);
        }
        if(outfitApi.stringLength!=0x10||outfitApi.stringChars!=0x14)
            throw std::runtime_error("Outfit: string layout mismatch");
        InitOutfitStyleBindings(game);
        outfitApi.ready=true;
        outfitPlayer.message="Ready; pick a local outfit";
        Log("[OUTFIT] Dressup.PutOnCloth/TakeOffCloth/GetAllClothIdList resolved");
    } catch(const std::exception& e) {
        outfitApi.ready=false;
        outfitApi.error=e.what();
        outfitPlayer.message=e.what();
        Log("[OUTFIT] Unavailable: %s",e.what());
    }
    OutfitPublishRuntime();

    // Config table access is independent: a failure leaves manual ids usable.
    try {
        Ptr common=FindImage("Assembly-Common.dll");
        if(!common) throw std::runtime_error("Assembly-Common.dll missing");
        Log("[OUTFIT] Catalog step 1: Assembly-Common image");
        outfitApi.excelManager=OutfitClass(common,"ExcelDataManager","_database",true);
        outfitApi.databaseField=OutfitStaticField(outfitApi.excelManager,"_database",
            "miHoYo.HYG.ExcelData.ExcelDatabase");
        try {
            outfitApi.ensureLoaded=Method(outfitApi.excelManager,"EnsureFullLoaded",
                "System.Void",{});
            OutfitSignature(outfitApi.ensureLoaded,true,"System.Void",{});
        } catch(const std::exception& e) {
            outfitApi.ensureLoaded=nullptr;
            Log("[OUTFIT] Optional EnsureFullLoaded unavailable: %s",e.what());
        }
        Log("[OUTFIT] Catalog step 2: ExcelDataManager._database");
        outfitApi.excelDatabase=OutfitClass(common,"ExcelDatabase","GetRootAsExcelDatabase");
        uint32_t align{};
        int databaseSize=api.valueSize(outfitApi.excelDatabase,&align);
        if(databaseSize<static_cast<int>(sizeof(void*)*2)||databaseSize>64)
            throw std::runtime_error("Outfit database size mismatch");
        outfitApi.databaseSize=static_cast<size_t>(databaseSize);
        // il2cpp value-type field offsets include a 16-byte object header; the
        // copied static value uses the real layout, so subtract the header.
        {
            Ptr iterator{};
            bool found=false;
            while(Ptr field=api.fields(outfitApi.excelDatabase,&iterator)) {
                if(strcmp(api.fieldName(field),"__p")) continue;
                if(strcmp(api.typeName(api.fieldType(field)),"Google.FlatBuffers.Table"))
                    throw std::runtime_error("Outfit database __p type mismatch");
                size_t offset=api.fieldOffset(field);
                if(offset<2*sizeof(void*)||offset-2*sizeof(void*)>outfitApi.databaseSize)
                    throw std::runtime_error("Outfit database __p offset mismatch");
                outfitApi.databaseTableOffset=offset-2*sizeof(void*);
                found=true;
                break;
            }
            if(!found) throw std::runtime_error("Outfit database __p field missing");
        }
        Log("[OUTFIT] Catalog step 3: ExcelDatabase layout");
        outfitApi.outfitTableProperty=Property(outfitApi.excelDatabase,"OutfitsCfgTable");
        OutfitSignature(outfitApi.outfitTableProperty,false,
            "miHoYo.HYG.ExcelData.BOutfitsCfgTable",{});
        outfitApi.tableClass=OutfitClass(common,"BOutfitsCfgTable","Rows");
        outfitApi.rowsLength=Property(outfitApi.tableClass,"RowsLength");
        outfitApi.rows=Method(outfitApi.tableClass,"Rows","miHoYo.HYG.ExcelData.BOutfitsCfg",
            {"System.Int32"});
        OutfitSignature(outfitApi.rowsLength,false,"System.Int32",{});
        OutfitSignature(outfitApi.rows,false,"miHoYo.HYG.ExcelData.BOutfitsCfg",{"System.Int32"});
        try {
            outfitApi.rowsByKey=Method(outfitApi.tableClass,"RowsByKey",
                "miHoYo.HYG.ExcelData.BOutfitsCfg",{"System.UInt32"});
            OutfitSignature(outfitApi.rowsByKey,false,
                "miHoYo.HYG.ExcelData.BOutfitsCfg",{"System.UInt32"});
        } catch(const std::exception&) {
            outfitApi.rowsByKey=nullptr;
        }
        Log("[OUTFIT] Catalog step 4: BOutfitsCfgTable");
        outfitApi.rowClass=OutfitClass(common,"BOutfitsCfg","GetMainKey");
        outfitApi.rowId=Property(outfitApi.rowClass,"id");
        outfitApi.rowName=Property(outfitApi.rowClass,"name");
        OutfitSignature(outfitApi.rowId,false,"System.UInt32",{});
        OutfitSignature(outfitApi.rowName,false,"System.String",{});
        Log("[OUTFIT] Catalog step 5: BOutfitsCfg");
        try {
            Ptr mscorlib=FindImage("mscorlib.dll");
            if(!mscorlib) throw std::runtime_error("mscorlib missing");
            outfitApi.typeClass=FindClass(mscorlib,"System","Type");
            outfitApi.getTypeFromHandle=Method(outfitApi.typeClass,"GetTypeFromHandle",
                "System.Type",{"System.RuntimeTypeHandle"});
            OutfitSignature(outfitApi.getTypeFromHandle,true,"System.Type",
                {"System.RuntimeTypeHandle"});
            outfitApi.runtimeHandleClass=FindClass(mscorlib,"System","RuntimeTypeHandle");
            Ptr iterator{};
            bool handleFound=false;
            while(Ptr field=api.fields(outfitApi.runtimeHandleClass,&iterator)) {
                if(strcmp(api.fieldName(field),"value")) continue;
                size_t offset=api.fieldOffset(field);
                if(offset<2*sizeof(void*)) throw std::runtime_error("RuntimeTypeHandle value offset");
                outfitApi.runtimeHandleValueOffset=offset-2*sizeof(void*);
                handleFound=true;
                break;
            }
            if(!handleFound) throw std::runtime_error("RuntimeTypeHandle value field missing");
            outfitApi.getTable=Method(outfitApi.excelManager,"GetTable",
                "miHoYo.HYG.IExcelDataTable",{"System.Type"});
            OutfitSignature(outfitApi.getTable,true,"miHoYo.HYG.IExcelDataTable",
                {"System.Type"});
            outfitApi.typeTableResolved=true;
            Log("[OUTFIT] GetTable(Type) catalog path resolved");
        } catch(const std::exception& e) {
            outfitApi.typeTableResolved=false;
            Log("[OUTFIT] GetTable(Type) path unavailable: %s",e.what());
        }
        auto optionalProperty=[&](const char* name,const char* result,Ptr& target) {
            try {
                Ptr property=Property(outfitApi.rowClass,name);
                OutfitSignature(property,false,result,{});
                target=property;
            } catch(const std::exception&) {
                target=nullptr;
            }
        };
        optionalProperty("setid","System.UInt32",outfitApi.rowSetId);
        try {
            outfitApi.rowIdCfg=Property(outfitApi.rowClass,"idCfg");
            OutfitSignature(outfitApi.rowIdCfg,false,"miHoYo.HYG.ExcelData.BIdCfg",{});
            outfitApi.idCfgClass=OutfitClass(common,"BIdCfg","GetMainKey");
            outfitApi.idCfgName=Property(outfitApi.idCfgClass,"name");
            OutfitSignature(outfitApi.idCfgName,false,"System.String",{});
        } catch(const std::exception& e) {
            outfitApi.rowIdCfg=nullptr;
            outfitApi.idCfgName=nullptr;
            Log("[OUTFIT] Optional localized name lookup unavailable: %s",e.what());
        }
        outfitApi.catalogResolved=true;
        outfits.SetCatalog(true,false,false,0,0,{});
        Log("[OUTFIT] Local BOutfitsCfg table bindings resolved");
    } catch(const std::exception& e) {
        outfitApi.catalogResolved=false;
        outfitApi.catalogError=e.what();
        outfitBuild.failed=true;
        outfits.SetCatalog(false,false,false,0,0,e.what());
        Log("[OUTFIT] Catalog unavailable: %s",e.what());
    }

    // Owned-suit fallback source. It reads the player's actual wardrobe suits,
    // so it produces valid ids even when the Excel config table is unavailable.
    try {
        Ptr manager=OutfitClass(game,"CsAppearanceManagerUtil","GetSuitDataList");
        outfitApi.getSuitList=Method(manager,"GetSuitDataList",
            "System.Collections.Generic.List<miHoYo.HYG.SuitItemData>",{});
        OutfitSignature(outfitApi.getSuitList,true,
            "System.Collections.Generic.List<miHoYo.HYG.SuitItemData>",{});
        outfitApi.suitDataClass=OutfitClass(game,"SuitItemData","outfitIds",true);
        outfitApi.suitOutfitIdsOffset=InstanceField(outfitApi.suitDataClass,"outfitIds",
            "System.Collections.Generic.List<System.UInt32>",sizeof(Ptr));
        outfitApi.suitIdOffset=InstanceField(outfitApi.suitDataClass,"suitId",
            "System.UInt32",sizeof(uint32_t));
        outfitApi.ownedResolved=true;
        Log("[OUTFIT] Owned-suit catalog source resolved");
    } catch(const std::exception& e) {
        outfitApi.ownedResolved=false;
        Log("[OUTFIT] Owned-suit catalog unavailable: %s",e.what());
    }
}

bool EnsureOutfits() {
    if(outfitApi.initialized) return outfitApi.ready&&!outfitApi.faulted;
    Ptr game=FindImage("Assembly-CSharp.dll");
    if(!game) {
        outfitApi.initialized=true;
        outfitApi.ready=false;
        outfitPlayer.message="Assembly-CSharp.dll is not available";
        Log("[OUTFIT] Deferred initialization failed: game image missing");
        OutfitPublishRuntime();
        return false;
    }
    InitOutfits(game);
    return outfitApi.ready&&!outfitApi.faulted;
}

bool ReadOutfitDatabase(std::array<unsigned char,64>& value) {
    value.fill(0);
    if(!outfitApi.databaseField||!api.fieldStaticGetValue) return false;
    __try {
        api.fieldStaticGetValue(outfitApi.databaseField,value.data());
        return true;
    } __except(OutfitIsFatal(GetExceptionCode())?EXCEPTION_EXECUTE_HANDLER:EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

bool AcquireOutfitTableViaType(Ptr& tableData) {
    tableData=nullptr;
    if(!outfitApi.typeTableResolved||!api.classGetType||!outfitApi.tableClass) return false;
    Ptr type=api.classGetType(outfitApi.tableClass);
    if(!type) return false;
    alignas(8) unsigned char handle[16]{};
    memcpy(handle+outfitApi.runtimeHandleValueOffset,&type,sizeof(type));
    Ptr handleArgs[]={handle};
    Ptr typeObject{};
    if(!TryInvokeObject(outfitApi.getTypeFromHandle,nullptr,handleArgs,typeObject)||!typeObject)
        return false;
    Ptr tableArgs[]={typeObject};
    Ptr boxed{};
    if(!TryInvokeObject(outfitApi.getTable,nullptr,tableArgs,boxed)||!boxed)
        return false;
    tableData=api.unbox(boxed);
    return tableData!=nullptr;
}

bool AcquireOutfitTable(Ptr& tableData) {
    tableData=nullptr;
    std::array<unsigned char,64> database{};
    if(!ReadOutfitDatabase(database)) {
        Log("[OUTFIT] Scan: _database read failed; trying GetTable(Type)");
        return AcquireOutfitTableViaType(tableData);
    }
    Ptr flat{};
    memcpy(&flat,database.data()+outfitApi.databaseTableOffset,sizeof(flat));
    if(!OutfitReadable(flat)) {
        Log("[OUTFIT] Scan: database flat pointer not readable: %p; trying GetTable(Type)",flat);
        return AcquireOutfitTableViaType(tableData);
    }
    Ptr boxed{};
    if(!TryInvokeObject(outfitApi.outfitTableProperty,database.data(),nullptr,boxed)||!boxed) {
        Log("[OUTFIT] Scan: OutfitsCfgTable getter returned no table; trying GetTable(Type)");
        return AcquireOutfitTableViaType(tableData);
    }
    tableData=api.unbox(boxed);
    if(!tableData) Log("[OUTFIT] Scan: OutfitsCfgTable unbox failed");
    return tableData!=nullptr;
}

bool OutfitLookupName(uint32_t id,std::string& name) {
    name.clear();
    if(!outfitApi.ready||outfitApi.faulted||!outfitApi.rowsByKey) return false;
    Ptr outfitTable{};
    if(!AcquireOutfitTable(outfitTable)) return false;
    Ptr args[]={&id};
    Ptr boxed{};
    if(!TryInvokeObject(outfitApi.rowsByKey,outfitTable,args,boxed)||!boxed) return false;
    Ptr row=api.unbox(boxed);
    if(!row) return false;
    return OutfitRowDisplayName(row,name);
}

void UpdateOutfitNameLookup() {
    uint32_t id{};
    if(!outfits.TakeNameLookup(id)) return;
    if(!EnsureOutfits()) {
        outfits.SetNameLookup(id,"",false);
        return;
    }
    std::string name;
    bool found=OutfitLookupName(id,name);
    outfits.SetNameLookup(id,std::move(name),found);
    Log("[OUTFIT] name lookup id=%u found=%d",id,found?1:0);
}

unsigned GuardOutfitNameLookup() {
    __try { UpdateOutfitNameLookup(); return 0; }
    __except(OutfitIsFatal(GetExceptionCode())?EXCEPTION_EXECUTE_HANDLER:EXCEPTION_CONTINUE_SEARCH) { return GetExceptionCode(); }
}

void OutfitFailCatalog(const std::string& error) {
    // Config data may still be loading at injection time. Keep the catalog
    // retryable instead of permanently disabling manual ids or the list.
    outfitBuild.started=false;
    outfitBuild.scanned=0;
    outfitBuild.total=0;
    outfitBuild.entries.clear();
    outfitBuild.seen.clear();
    outfitBuild.attempts=0;
    outfitBuild.retryAt=GetTickCount64()+30000;
    outfitApi.catalogError=error;
    outfits.SetCatalog(true,false,false,0,0,error);
    Log("[OUTFIT] Catalog paused: %s",error.c_str());
}

bool ReadOwnedSuits(std::vector<OutfitEntry>& result) {
    result.clear();
    if(!outfitApi.ownedResolved||!outfitApi.getSuitList) return false;
    Ptr list{};
    if(!TryInvokeObject(outfitApi.getSuitList,nullptr,nullptr,list)||!list) return false;
    auto* object=static_cast<unsigned char*>(list);
    Ptr items{};
    int32_t size{};
    memcpy(&items,object+OutfitListItemsOffset,sizeof(items));
    memcpy(&size,object+OutfitListSizeOffset,sizeof(size));
    if(size<0||size>1024) return false;
    if(!size) return true;
    if(!OutfitReadable(items)) return false;
    int64_t capacity{};
    memcpy(&capacity,static_cast<unsigned char*>(items)+OutfitArrayLengthOffset,sizeof(capacity));
    if(capacity<size||capacity>1024) return false;
    auto* data=static_cast<unsigned char*>(items)+OutfitArrayDataOffset;
    if(!OutfitReadable(data)) return false;
    std::unordered_set<uint32_t> seen;
    for(int32_t i=0;i<size;++i) {
        Ptr suit{};
        memcpy(&suit,data+static_cast<size_t>(i)*sizeof(Ptr),sizeof(Ptr));
        if(!suit||!OutfitReadable(suit)||api.objectClass(suit)!=outfitApi.suitDataClass) continue;
        uint32_t suitId{};
        memcpy(&suitId,static_cast<unsigned char*>(suit)+outfitApi.suitIdOffset,sizeof(suitId));
        Ptr idsList{};
        memcpy(&idsList,static_cast<unsigned char*>(suit)+outfitApi.suitOutfitIdsOffset,sizeof(idsList));
        std::vector<uint32_t> ids;
        if(!OutfitReadList(idsList,ids,64)) continue;
        for(uint32_t id:ids) {
            if(!ValidOutfitId(id)||!seen.insert(id).second) continue;
            result.push_back({id,suitId,""});
        }
    }
    return true;
}

bool TryOwnedCatalog() {
    std::vector<OutfitEntry> entries;
    if(!ReadOwnedSuits(entries)||entries.empty()) return false;
    std::sort(entries.begin(),entries.end(),
        [](const OutfitEntry& a,const OutfitEntry& b) { return a.id<b.id; });
    size_t count=entries.size();
    outfits.PublishCatalog(std::move(entries));
    outfitBuild.done=true;
    outfitBuild.requested=true;
    Log("[OUTFIT] Catalog ready from owned suits: %zu ids",count);
    return true;
}

// When the Excel table is unavailable, fall back to the player's owned suits
// once before pausing; owned ids are always valid for the local player.
void OutfitPauseOrOwned(const std::string& error) {
    if(!outfitBuild.ownedTried) {
        outfitBuild.ownedTried=true;
        if(TryOwnedCatalog()) return;
    }
    OutfitFailCatalog(error);
}

void UpdateOutfitCatalog(ULONGLONG now) {
    bool requested=outfits.TakeCatalogRequest();
    if(requested) {
        if(!outfitApi.initialized) EnsureOutfits();
        if(!outfitApi.catalogResolved) {
            // Excel bindings failed: try the owned-suit source directly.
            if(!outfitBuild.ownedTried) {
                outfitBuild.ownedTried=true;
                if(TryOwnedCatalog()) return;
            }
            outfits.SetCatalog(false,false,false,0,0,
                outfitApi.catalogError.empty()?"Outfit catalog unavailable":outfitApi.catalogError);
            return;
        }
    }
    if(requested&&outfitApi.catalogResolved&&!outfitBuild.failed) {
        // A manual request starts a fresh scan, or refreshes a completed list.
        outfitBuild.requested=true;
        outfitBuild.started=false;
        outfitBuild.done=false;
        outfitBuild.scanned=0;
        outfitBuild.total=0;
        outfitBuild.attempts=0;
        outfitBuild.retryAt=0;
        outfitBuild.entries.clear();
        outfitBuild.seen.clear();
        outfitBuild.ownedTried=false;
        outfitApi.catalogError.clear();
        outfits.SetCatalog(true,false,false,0,0,{});
        Log("[OUTFIT] Catalog requested by user");
    }
    if(!outfitApi.catalogResolved||outfitBuild.failed||!outfitBuild.requested||outfitBuild.done) return;
    if(now<outfitBuild.retryAt) return;
    if(!outfitBuild.started) {
        if(outfitApi.ensureLoaded) {
            Ptr ignored{};
            if(!TryInvokeObject(outfitApi.ensureLoaded,nullptr,nullptr,ignored))
                Log("[OUTFIT] Scan: EnsureFullLoaded call failed");
        }
        Ptr outfitTable{};
        if(!AcquireOutfitTable(outfitTable)) {
            outfitBuild.retryAt=now+2000;
            Log("[OUTFIT] Scan: table unavailable (attempt %u)",outfitBuild.attempts+1);
            if(++outfitBuild.attempts>=5) OutfitPauseOrOwned("Outfit config table is not loaded");
            return;
        }
        Log("[OUTFIT] Scan: table acquired");
        int length{};
        if(!TryInvokeValue(outfitApi.rowsLength,outfitTable,nullptr,length)||length<=0) {
            outfitBuild.retryAt=now+2000;
            Log("[OUTFIT] Scan: RowsLength read failed (attempt %u)",outfitBuild.attempts+1);
            if(++outfitBuild.attempts>=5) OutfitPauseOrOwned("Outfit config table is empty");
            return;
        }
        outfitBuild.total=static_cast<uint32_t>(std::min(length,20000));
        outfitBuild.started=true;
        outfits.SetCatalog(true,true,false,0,outfitBuild.total,{});
        Log("[OUTFIT] Catalog scan started: rows=%d%s",length,length>20000?" (truncated)":"");
    }
    Ptr outfitTable{};
    if(!AcquireOutfitTable(outfitTable)) {
        OutfitPauseOrOwned("Outfit config table became unavailable");
        return;
    }
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::milliseconds(1);
    unsigned skipped{};
    while(outfitBuild.scanned<outfitBuild.total) {
        uint32_t index=outfitBuild.scanned++;
        Ptr args[]={&index};
        Ptr boxed{};
        if(!TryInvokeObject(outfitApi.rows,outfitTable,args,boxed)||!boxed) { ++skipped; continue; }
        Ptr row=api.unbox(boxed);
        if(!row) { ++skipped; continue; }
        uint32_t id{};
        if(!TryInvokeValue(outfitApi.rowId,row,nullptr,id)||!ValidOutfitId(id)) { ++skipped; continue; }
        std::string name;
        if(!OutfitRowDisplayName(row,name)) { ++skipped; continue; }
        if(!outfitBuild.seen.insert(id).second) continue;
        uint32_t setId{};
        if(outfitApi.rowSetId) TryInvokeValue(outfitApi.rowSetId,row,nullptr,setId);
        outfitBuild.entries.push_back({id,setId,std::move(name)});
        if(outfitBuild.entries.size()==1)
            Log("[OUTFIT] Scan: first row parsed id=%u name=%s",id,outfitBuild.entries.front().name.c_str());
        if((outfitBuild.scanned&15)==0&&std::chrono::steady_clock::now()>=deadline) break;
    }
    outfits.SetCatalog(true,true,false,outfitBuild.scanned,outfitBuild.total,{});
    if(skipped>512&&outfitBuild.entries.empty()) {
        OutfitPauseOrOwned("Outfit rows could not be read");
        return;
    }
    if(outfitBuild.scanned<outfitBuild.total) return;
    if(outfitBuild.entries.empty()) {
        OutfitPauseOrOwned("No player outfit rows matched the catalog filters");
        return;
    }
    // Classify each entry once so the list can filter by 服装 / 发型 / 瞳型.
    if(outfitApi.getAppearanceAttrib&&outfitBuild.entries.size()<=4000) {
        unsigned hair{},eyes{},other{};
        for(auto& entry:outfitBuild.entries) {
            int attrib{-1}; Ptr attribArgs[]={&entry.id};
            if(!TryInvokeValue(outfitApi.getAppearanceAttrib,nullptr,attribArgs,attrib)) { entry.kind=0; continue; }
            if(attrib==outfitApi.hairStyleAttrib||attrib==2) { entry.kind=1; ++hair; }
            else if(attrib==outfitApi.eyesStyleAttrib||attrib==3) { entry.kind=2; ++eyes; }
            else if(attrib>=1&&attrib<=8) { entry.kind=3; ++other; }
            else entry.kind=0;
        }
        Log("[OUTFIT] Catalog classified: hair=%u eyes=%u other=%u",hair,eyes,other);
    }
    std::sort(outfitBuild.entries.begin(),outfitBuild.entries.end(),
        [](const OutfitEntry& a,const OutfitEntry& b) {
            if(a.name!=b.name) return a.name<b.name;
            return a.id<b.id;
        });
    uint32_t total=outfitBuild.total;
    size_t count=outfitBuild.entries.size();
    outfits.PublishCatalog(std::move(outfitBuild.entries));
    outfitBuild.done=true;
    Log("[OUTFIT] Catalog ready: %zu named outfits from %u rows",count,total);
}

unsigned GuardOutfitCatalog(ULONGLONG now) {
    __try { UpdateOutfitCatalog(now); return 0; }
    __except(OutfitIsFatal(GetExceptionCode())?EXCEPTION_EXECUTE_HANDLER:EXCEPTION_CONTINUE_SEARCH) { return GetExceptionCode(); }
}

bool OutfitConfirmed(const std::array<unsigned char,16>& entity,uint32_t id,
    const std::vector<uint32_t>& worn) {
    if(WearingOutfit(worn,id)) return true;
    if(outfitApi.isClothOn) {
        Ptr args[]={const_cast<unsigned char*>(entity.data()),&id};
        bool on{};
        if(TryInvokeValue(outfitApi.isClothOn,nullptr,args,on)&&on) return true;
    }
    return false;
}

void ApplyOutfitCore(std::array<unsigned char,16>& entity,uint32_t id) {
    if(!EnsureOutfits()) {
        outfitPlayer.message=outfitApi.error.empty()?"Outfit initialization failed":outfitApi.error;
        OutfitPublishRuntime();
        return;
    }
    if(outfitApi.faulted) {
        outfitPlayer.message="Outfit runtime is unavailable";
        OutfitPublishRuntime();
        return;
    }
    if(!ValidOutfitId(id)) {
        outfitPlayer.message="Invalid outfit id";
        OutfitPublishRuntime();
        return;
    }
    ThreadScope scope(InOutfit);
    if(!scope.entered) return;
    if(!outfitPlayer.captured) {
        std::vector<uint32_t> current;
        if(OutfitReadWorn(entity,current)&&!current.empty()) {
            outfitPlayer.original=current;
            outfitPlayer.captured=true;
        } else {
            outfitPlayer.message="Original outfit could not be read; restore is unavailable";
        }
    }
    if(!outfitPlayer.stylesCaptured&&outfitApi.getEquippedAppearance) {
        uint32_t hair{},eyes{};
        int hairAttrib=outfitApi.hairStyleAttrib,eyesAttrib=outfitApi.eyesStyleAttrib;
        Ptr hairArgs[]={&hairAttrib},eyesArgs[]={&eyesAttrib};
        if(TryInvokeValue(outfitApi.getEquippedAppearance,nullptr,hairArgs,hair)&&
           TryInvokeValue(outfitApi.getEquippedAppearance,nullptr,eyesArgs,eyes)) {
            outfitPlayer.originalHairStyle=hair;
            outfitPlayer.originalEyesStyle=eyes;
            outfitPlayer.stylesCaptured=true;
        }
    }
    bool save=false,perform=false;
    Ptr args[]={entity.data(),&id,&save,&perform};
    Ptr ignored{};
    bool called=TryInvokeObject(outfitApi.putOn,nullptr,args,ignored);
    // Hair style / eyes style ids are appearance attributes, not cloth items, so
    // the cloth call alone never applies them. EquipStyle resolves the attribute
    // type from the style config itself.
    bool styleCalled=false;
    if(outfitApi.equipStyle) {
        Ptr styleArgs[]={entity.data(),&id,&perform};
        styleCalled=TryInvokeObject(outfitApi.equipStyle,nullptr,styleArgs,ignored);
        // Track what we just applied: the game's own record keeps the server value,
        // so this is the only reliable "currently worn" source for styles.
        if(styleCalled&&outfitApi.getAppearanceAttrib) {
            int attrib{};
            Ptr attribArgs[]={&id};
            if(TryInvokeValue(outfitApi.getAppearanceAttrib,nullptr,attribArgs,attrib)) {
                if(attrib==outfitApi.hairStyleAttrib) outfitPlayer.liveHair=id;
                else if(attrib==outfitApi.eyesStyleAttrib) outfitPlayer.liveEyes=id;
                Log("[OUTFIT] applied style id=%u attrib=%d -> hair=%u eyes=%u",
                    id,attrib,outfitPlayer.liveHair,outfitPlayer.liveEyes);
            }
        }
    }
    called=called||styleCalled;
    std::vector<uint32_t> worn;
    bool read=OutfitReadWorn(entity,worn);
    bool confirmed=called&&OutfitConfirmed(entity,id,worn);
    if(read) outfitPlayer.worn=worn;
    outfitPlayer.applied=confirmed;
    if(confirmed) outfitPlayer.appliedId=id;
    if(confirmed) outfitPlayer.message="Local outfit applied";
    else if(called) outfitPlayer.message="Call completed but the game did not confirm the outfit";
    else outfitPlayer.message="PutOnCloth call failed; see ཉིན་དེབ.log";
    outfitPlayer.nextRefresh=GetTickCount64()+1000;
    Log("[OUTFIT] apply id=%u called=%d read=%d worn=%zu confirmed=%d",id,called?1:0,read?1:0,
        outfitPlayer.worn.size(),confirmed?1:0);
    OutfitPublishRuntime();
}

unsigned GuardApplyOutfit(std::array<unsigned char,16>& entity,uint32_t id) {
    __try { ApplyOutfitCore(entity,id); return 0; }
    __except(OutfitIsFatal(GetExceptionCode())?EXCEPTION_EXECUTE_HANDLER:EXCEPTION_CONTINUE_SEARCH) { return GetExceptionCode(); }
}

void RestoreOutfitCore(std::array<unsigned char,16>& entity) {
    if(!EnsureOutfits()) {
        outfitPlayer.message=outfitApi.error.empty()?"Outfit initialization failed":outfitApi.error;
        OutfitPublishRuntime();
        return;
    }
    if(outfitApi.faulted) {
        outfitPlayer.message="Outfit runtime is unavailable";
        OutfitPublishRuntime();
        return;
    }
    if(!outfitPlayer.captured) {
        outfitPlayer.message="No original outfit snapshot for this session";
        OutfitPublishRuntime();
        return;
    }
    ThreadScope scope(InOutfit);
    if(!scope.entered) return;
    std::vector<uint32_t> current;
    if(!OutfitReadWorn(entity,current)) {
        outfitPlayer.message="Worn clothes could not be read; restore skipped";
        OutfitPublishRuntime();
        return;
    }
    auto plan=BuildOutfitRestorePlan(outfitPlayer.original,current);
    unsigned failures{};
    for(uint32_t id:plan.takeOff) {
        bool save=false,perform=false;
        Ptr args[]={entity.data(),&id,&save,&perform};
        Ptr ignored{};
        if(!TryInvokeObject(outfitApi.takeOff,nullptr,args,ignored)) ++failures;
    }
    for(uint32_t id:plan.putOn) {
        bool save=false,perform=false;
        Ptr args[]={entity.data(),&id,&save,&perform};
        Ptr ignored{};
        if(!TryInvokeObject(outfitApi.putOn,nullptr,args,ignored)) ++failures;
    }
    // Restore the captured hair / eyes style through the style attribute path.
    if(outfitApi.equipStyle&&outfitPlayer.stylesCaptured) {
        bool perform=false;
        Ptr ignored{};
        for(uint32_t style:{outfitPlayer.originalHairStyle,outfitPlayer.originalEyesStyle}) {
            if(!style) continue;
            Ptr args[]={entity.data(),&style,&perform};
            if(!TryInvokeObject(outfitApi.equipStyle,nullptr,args,ignored)) ++failures;
        }
    }
    std::vector<uint32_t> after;
    bool read=OutfitReadWorn(entity,after);
    bool restored=false;
    if(read) {
        restored=std::all_of(outfitPlayer.original.begin(),outfitPlayer.original.end(),
            [&](uint32_t id) { return WearingOutfit(after,id); });
        for(uint32_t id:after) if(ValidOutfitId(id)&&!WearingOutfit(outfitPlayer.original,id)) restored=false;
    }
    if(read) outfitPlayer.worn=after;
    outfitPlayer.applied=false;
    outfitPlayer.appliedId=0;
    outfitPlayer.nextRefresh=GetTickCount64()+1000;
    if(plan.takeOff.empty()&&plan.putOn.empty()) outfitPlayer.message="Outfit already matches the original snapshot";
    else if(restored) outfitPlayer.message="Original outfit restored";
    else if(read) outfitPlayer.message="Restore sent but the game did not confirm every item";
    else outfitPlayer.message="Restore sent; worn list could not be read back";
    if(failures) outfitPlayer.message+=" (some calls failed)";
    Log("[OUTFIT] restore takeOff=%zu putOn=%zu failures=%u read=%d confirmed=%d",
        plan.takeOff.size(),plan.putOn.size(),failures,read?1:0,restored?1:0);
    OutfitPublishRuntime();
}

unsigned GuardRestoreOutfit(std::array<unsigned char,16>& entity) {
    __try { RestoreOutfitCore(entity); return 0; }
    __except(OutfitIsFatal(GetExceptionCode())?EXCEPTION_EXECUTE_HANDLER:EXCEPTION_CONTINUE_SEARCH) { return GetExceptionCode(); }
}

void OutfitFault() {
    outfitApi.faulted=true;
    outfitApi.ready=false;
    outfitPlayer.message="Native outfit access fault; feature stopped. See ཉིན་དེབ.log";
    Log("[OUTFIT] Native access fault; local outfit feature stopped");
    OutfitPublishRuntime();
}

void ApplyOutfitSetCore(std::array<unsigned char,16>& entity,const std::string& csv) {
    if(!EnsureOutfits()||outfitApi.faulted) {
        outfitPlayer.message="Outfit runtime is unavailable";
        OutfitPublishRuntime();
        return;
    }
    ThreadScope scope(InOutfit);
    if(!scope.entered) return;
    std::string clothes=csv; uint32_t hair{},eyes{};
    auto bar=clothes.find('|');
    if(bar!=std::string::npos) {
        std::string tail=clothes.substr(bar+1);
        clothes.resize(bar);
        auto bar2=tail.find('|');
        hair=uint32_t(std::strtoul(tail.c_str(),nullptr,10));
        if(bar2!=std::string::npos) eyes=uint32_t(std::strtoul(tail.c_str()+bar2+1,nullptr,10));
    }
    unsigned applied{};
    size_t start{};
    while(start<=clothes.size()) {
        size_t comma=clothes.find(',',start);
        std::string token=clothes.substr(start,comma==std::string::npos?std::string::npos:comma-start);
        start=(comma==std::string::npos)?clothes.size()+1:comma+1;
        uint32_t id=uint32_t(std::strtoul(token.c_str(),nullptr,10));
        if(!ValidOutfitId(id)) continue;
        bool save=false,perform=false;
        Ptr args[]={entity.data(),&id,&save,&perform};
        Ptr ignored{};
        if(TryInvokeObject(outfitApi.putOn,nullptr,args,ignored)) ++applied;
    }
    if(outfitApi.equipStyle) {
        bool perform=false; Ptr ignored{};
        for(uint32_t style:{hair,eyes}) {
            if(!style) continue;
            Ptr args[]={entity.data(),&style,&perform};
            TryInvokeObject(outfitApi.equipStyle,nullptr,args,ignored);
        }
    }
    std::vector<uint32_t> worn;
    if(OutfitReadWorn(entity,worn)) outfitPlayer.worn=worn;
    outfitPlayer.liveHair=hair;
    outfitPlayer.liveEyes=eyes;
    char line[96]{}; sprintf_s(line,"Applied %u item(s) from a saved outfit set",applied);
    outfitPlayer.message=line;
    outfitPlayer.nextRefresh=GetTickCount64()+500;
    Log("[OUTFIT] preset applied: hair=%u eyes=%u calls=%u",hair,eyes,applied);
    OutfitPublishRuntime();
}

void TrackOutfits(const Snapshot& s,std::array<unsigned char,16>& entity) {
    if(!outfitApi.initialized) { OutfitPublishRuntime(); return; }
    if(!outfitApi.ready||outfitApi.faulted) { OutfitPublishRuntime(); return; }
    if(!s.playerReady) {
        if(outfitPlayer.guid&&outfitPlayer.message.empty())
            outfitPlayer.message="Waiting for the local player";
        OutfitPublishRuntime();
        return;
    }
    if(outfitPlayer.guid!=s.playerGuid) {
        OutfitResetPlayer(s.playerGuid,s.playerSerial);
        return;
    }
    // Scene reloads may recreate the entity with a new serial while the same
    // player/account keeps the captured original outfit.
    if(outfitPlayer.serial!=s.playerSerial) outfitPlayer.serial=s.playerSerial;
    std::string setCsv;
    if(outfits.TakeSetApply(setCsv)) { ApplyOutfitSetCore(entity,setCsv); return; }
    auto now=GetTickCount64();
    if(now<outfitPlayer.nextRefresh) return;
    outfitPlayer.nextRefresh=now+1000;
    std::vector<uint32_t> worn;
    // Read the equipped hair / eyes style every refresh, independent of the cloth
    // list, so the menu and the saved sets always have the style ids.
    if(outfitApi.getEquippedAppearance) {
        uint32_t hair{},eyes{};
        int hairAttrib=outfitApi.hairStyleAttrib,eyesAttrib=outfitApi.eyesStyleAttrib;
        Ptr hairArgs[]={&hairAttrib},eyesArgs[]={&eyesAttrib};
        bool okHair=TryInvokeValue(outfitApi.getEquippedAppearance,nullptr,hairArgs,hair);
        bool okEyes=TryInvokeValue(outfitApi.getEquippedAppearance,nullptr,eyesArgs,eyes);
        // Seed once from the game record, then keep the tracked values: the record
        // does not follow a local EquipStyle and would overwrite them.
        if(okHair&&!outfitPlayer.liveHair) outfitPlayer.liveHair=hair;
        if(okEyes&&!outfitPlayer.liveEyes) outfitPlayer.liveEyes=eyes;
        static uint32_t lastHair{},lastEyes{};
        if(okHair&&okEyes&&(hair!=lastHair||eyes!=lastEyes)) {
            lastHair=hair; lastEyes=eyes;
            Log("[OUTFIT] equipped styles hair=%u eyes=%u (attrib %d/%d)",hair,eyes,hairAttrib,eyesAttrib);
        }
    }
    if(OutfitReadWorn(entity,worn)) {
        outfitPlayer.worn=worn;
        if(outfitPlayer.applied&&!WearingOutfit(worn,outfitPlayer.appliedId)) {
            outfitPlayer.applied=false;
            outfitPlayer.message="The game no longer reports the custom outfit as worn";
            Log("[OUTFIT] Applied outfit id=%u is no longer worn",outfitPlayer.appliedId);
        }
        OutfitPublishRuntime();
    } else {
        OutfitPublishRuntime();
    }
}

unsigned GuardTrackOutfits(const Snapshot& s,std::array<unsigned char,16>& entity) {
    __try { TrackOutfits(s,entity); return 0; }
    __except(OutfitIsFatal(GetExceptionCode())?EXCEPTION_EXECUTE_HANDLER:EXCEPTION_CONTINUE_SEARCH) { return GetExceptionCode(); }
}
