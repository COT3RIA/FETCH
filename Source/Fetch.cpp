#include "Engine.h"
#include <BinaryData.h>

struct Fetch : AudioProcessor {
    Fetch(): AudioProcessor(BusesProperties().withInput("In",AudioChannelSet::stereo(),true)
                          .withOutput("Out",AudioChannelSet::stereo(),true)){
        PropertiesFile::Options opt;
        opt.applicationName="FETCH"; opt.folderName="COTERIA";opt.filenameSuffix="settings";
        opt.osxLibrarySubFolder="Application Support";
        prefs.setStorageParameters(opt);
        ru=prefs.getUserSettings()->getBoolValue("ru",true);
        light=prefs.getUserSettings()->getBoolValue("light");
    }
    ApplicationProperties prefs;
    bool ru=true,light=false;
    std::shared_ptr<Clip> clip;
    std::atomic<int> a{0},b{0},seek{-1},head{0};
    std::atomic<bool> playing{false},loop{false};
    std::atomic<float> gain{0.75f};
    double pos=0,rate=44100;
    String format="WAV",quality="24-bit";
    void install(std::shared_ptr<Clip> c){
        const ScopedLock lock(getCallbackLock());
        playing=false;clip=c;a=head=0;b=c->data.getNumSamples();seek=0;
    }
    void prepareToPlay(double sr,int) override {rate=sr;}
    void releaseResources() override {}
    void processBlock(AudioBuffer<float>& buf,MidiBuffer&) override {
        if(wrapperType==wrapperType_Standalone)buf.clear();
        if(!clip||!playing||isNonRealtime())return;
        auto& d=clip->data;
        int from=a,to=b,next=seek.exchange(-1);
        if(next>=0)pos=next;
        if(from>=to)return;
        if(pos<from||pos>=to)pos=from;
        for(int i=0;i<buf.getNumSamples();i++){
            if(pos>=to){
                pos=from;
                if(!loop){playing=false;break;}
            }
            int j=int(pos);
            for(int ch=0;ch<buf.getNumChannels();ch++){
                auto* ptr=d.getReadPointer(jmin(ch,d.getNumChannels()-1));
                buf.addSample(ch,i,gain.load()*(ptr[j]+float(pos-j)*(ptr[jmin(j+1,to-1)]-ptr[j])));
            }
            pos+=clip->rate/rate;
        }
        head=jmin(to,int(pos));
    }
    const String getName()const override{return "FETCH";}
    bool acceptsMidi()const override{return false;}
    bool producesMidi()const override{return false;}
    double getTailLengthSeconds()const override{return 0;}
    int getNumPrograms()override{return 1;}
    int getCurrentProgram()override{return 0;}
    void setCurrentProgram(int)override{}
    const String getProgramName(int)override{return {};}
    void changeProgramName(int,const String&)override{}
    void getStateInformation(MemoryBlock& block)override{
        MemoryOutputStream os(block,false);os.writeString(format);os.writeString(quality);os.writeFloat(gain);os.writeBool(loop);
    }
    void setStateInformation(const void* ptr,int size)override{
        MemoryInputStream is(ptr,size,false);
        auto f=is.readString(),q=is.readString();
        if(f=="WAV"||f=="FLAC"||f=="MP3"){
            format=f;quality=q;gain=jlimit(0.f,1.f,is.readFloat());loop=is.readBool();
        }
    }
    bool hasEditor()const override{return true;}
    AudioProcessorEditor* createEditor()override;
};

struct Panel : AudioProcessorEditor, Timer, FileDragAndDropTarget {
    Fetch& p;
    Image ref=ImageCache::getFromMemory(BinaryData::reference_png,BinaryData::reference_pngSize);
    TextEditor field;
    LookAndFeel_V4 skin;
    std::unique_ptr<FileChooser> chooser;
    std::unique_ptr<Job> job;
    String message;
    File ready;
    bool drag=false,readyFull=false;
    int mode=0,anchor=0;
    float zoom=1,offset=0;
    Colour ink,accent,bg;
    String t(const char* en,const char* ru)const{return String::fromUTF8(p.ru?ru:en);}
    int count()const{return p.clip?p.clip->data.getNumSamples():0;}
    float scale()const{return getWidth()/1514.f;}
    Panel(Fetch& proc):AudioProcessorEditor(proc),p(proc){
        setLookAndFeel(&skin);
        addAndMakeVisible(field);
        field.setMultiLine(false);
        field.onReturnKey=[this]{fetch();};
        setResizable(true,true);
        getConstrainer()->setFixedAspectRatio(1514./1039);
        setResizeLimits(757,520,1817,1247);
        setSize(1060,727);
        theme();
        startTimerHz(25);
    }
    ~Panel()override {p.playing=false;setLookAndFeel(nullptr);}
    void resized()override{
        float s=scale();
        field.setBounds(roundToInt(565*s),roundToInt(79*s),roundToInt(713*s),roundToInt(42*s));
        field.setFont(Font(Font::getDefaultMonospacedFontName(),30*s,0));field.applyFontToAllText(field.getFont());
    }
    void theme(){
        bg=Colour(p.light?0xffefe7d5:0xff09130f);
        ink=Colour(p.light?0xff171e19:0xfff6e8ca);
        accent=Colour(p.light?0xffa43216:0xffff6334);
        for(int id:{TextEditor::backgroundColourId,TextEditor::outlineColourId,TextEditor::focusedOutlineColourId})
            field.setColour(id,Colours::transparentBlack);
        field.setColour(TextEditor::textColourId,ink);field.applyColourToAllText(ink);
        field.setTextToShowWhenEmpty(t("Paste HTTPS link…","Вставьте HTTPS-ссылку…"),ink.withAlpha(.65f));
        skin.setColour(PopupMenu::backgroundColourId,bg);
        skin.setColour(PopupMenu::textColourId,ink);
        skin.setColour(PopupMenu::highlightedBackgroundColourId,Colour(0xffa5351e));
        repaint();
    }
    String stamp(int samples)const{
        int ms=p.clip?roundToInt(1000.*samples/p.clip->rate):0;
        return String::formatted("%02d:%02d.%03d",ms/60000,ms/1000%60,ms%1000);
    }
    int sx(int sample)const{return 34+roundToInt(1418*zoom*(float(sample)/jmax(1,count())-offset));}
    int sampleAt(float x)const{return jlimit(0,count(),roundToInt(count()*(offset+(x-34)/(1418*zoom))));}
    void paint(Graphics& g)override{
        g.fillAll(bg);g.addTransform(AffineTransform::scale(scale()));
        auto art=[&](int x,int y,int w,int h){g.drawImage(ref,x,y,w,h,x,y,w,h);};
        auto label=[&](String s,int x,int y,int w,int h,int size,bool centre=false,bool italic=false){
            g.setFont(Font(italic?"Georgia":Font::getDefaultMonospacedFontName(),float(size),italic?Font::italic:0));
            g.drawText(s,x,y,w,h,centre?Justification::centred:Justification::centredLeft);
        };
        auto box=[&](int x,int y,int w,int h,String s,bool red=false){
            if(red){g.setColour(Colour(0xffa0331c));g.fillRoundedRectangle(x,y,w,h,7);}
            g.setColour(red?Colour(0xffff6838):ink);
            g.drawRoundedRectangle(x,y,w,h,7,1.6f);
            g.setColour(red?Colour(0xffffefd5):ink);label(s,x+7,y,w-(x==1295?28:14),h,x==1295?23:27,true);g.setColour(ink);
        };
        if(!p.light){
            g.setOpacity(.4f);
            g.drawImage(ref,0,0,1514,1039,320,980,715,49);
            g.setOpacity(1);
            art(0,0,530,220);art(1300,0,185,69);
        }else{
            g.setColour(ink);label("C O T E R I A",44,32,390,40,26);
            label("FETCH",30,48,425,151,154,false,true);
            g.setColour(accent);g.drawLine(464,198,504,33,3);
            g.setColour(ink);label("↶",1310,0,85,70,53,true);label("⚙",1398,0,80,70,48,true);
        }
        g.setColour(ink.withAlpha(.6f));
        for(int y:{224,344,879})g.drawHorizontalLine(y,0,1514);
        for(int x:{449,608,896,1123,1270})g.drawVerticalLine(x,247,322);
        for(int x:{326,859,1184})g.drawVerticalLine(x,759,840);
        g.setColour(ink);g.drawRoundedRectangle(556,74,896,51,6,1.5);
        g.drawVerticalLine(1288,74,125);
        label(t("Paste","Вставить"),1290,74,160,51,26,true);
        box(556,144,240,46,p.format);box(826,144,236,46,p.quality);
        box(1138,144,314,46,job?t("Cancel","Отмена"):t("Fetch","Загрузить"),true);
        g.setColour(accent);g.drawLine(32,247,32,322,2);
        auto c=p.clip;
        g.setColour(ink);label(c?c->title:t("No audio","Нет аудио"),54,240,378,84,55,false,true);
        auto meta=[&](int x,int w,String name,String value){
            label(name,x,248,w,32,18);label(value,x,278,w,42,w==245?21:30);
        };
        meta(484,115,t("FORMAT","ФОРМАТ"),p.format);
        meta(641,245,t("QUALITY","КАЧЕСТВО"),p.quality+(c?" / "+String(c->rate/1000.,1)+" kHz":""));
        meta(928,190,t("LENGTH","ДЛИНА"),stamp(count()));
        meta(1158,105,t("BPM","ТЕМП"),c?c->tempo:"-");
        meta(1302,205,t("KEY","ТОНАЛЬНОСТЬ"),c?c->key:"-");
        g.setColour(ink.withAlpha(.035f));g.fillRect(34,430,1418,294);
        g.setColour(ink);
        g.drawHorizontalLine(430,34,1452);g.drawHorizontalLine(723,34,1452);
        if(c){
            for(int i=0;i<=36;i++){
                int x=34+i*1418/36;g.drawVerticalLine(x,i%4?416:402,430);
                if(i%4==0)label(count()/zoom<c->rate*10?String(sampleAt(x)/c->rate,2):stamp(sampleAt(x)).substring(0,5),jmax(0,x-45),373,90,30,22,true);
            }
            int l=sx(p.a),r=sx(p.b);
            Graphics::ScopedSaveState save(g);g.reduceClipRegion(32,430,1423,300);
            g.setColour(accent.withAlpha(.22f));g.fillRect(l,430,r-l,294);
            g.setColour(ink);
            for(int x=34;x<1452;x++){
                int lo=jmin((int)c->peaks.size()-1,sampleAt(x)/256),hi=jmin((int)c->peaks.size(),1+sampleAt(x+1)/256);
                float h=jlimit(1.f,146.f,145.f**std::max_element(c->peaks.begin()+lo,c->peaks.begin()+hi));
                g.drawVerticalLine(x,577-h,577+h);
            }
            g.setColour(accent);
            for(int x:{l,r}){g.fillRect(x-2,430,4,294);g.fillRect(x-7,557,14,40);}
            g.fillRect(sx(p.head),430,3,300);
        }else label(t("Open a file or drop audio here","Открыть файл или перетащить аудио сюда"),100,510,1290,120,34,true);
        g.setColour(ink);g.drawEllipse(29,748,99,99,2);
        if(p.playing){g.fillRect(64,780,10,37);g.fillRect(84,780,10,37);}
        else {Path tri;tri.addTriangle(66,776,66,819,100,797);g.fillPath(tri);}
        box(158,773,140,53,t("Loop","Цикл"),p.loop);
        label(stamp(p.a)+" – "+stamp(p.b)+" ("+String(c?(p.b-p.a)/c->rate:0.,3)+" s)",353,754,490,44,25);
        g.setColour(accent);label(t("Playhead  ","Позиция  ")+stamp(p.head),353,798,490,42,24);
        auto slider=[&](int x,int w,String title,float v){
            g.setColour(ink);label(title,x,750,w,40,23);g.drawLine(x,804,x+w,804,3);g.fillEllipse(x+v*w-11,793,22,22);
        };
        slider(887,190,t("Volume","Громкость"),p.gain);label(String(Decibels::gainToDecibels(p.gain.load()),1)+" dB",1093,780,84,46,20);
        slider(1220,231,t("Zoom","Масштаб"),(zoom-1)/31);
        box(32,903,508,68,t("Drag selection","Перетащить отрезок")+"   "+stamp(p.b-p.a),true);
        box(583,903,510,68,t("Drag full file","Перетащить файл")+"   "+stamp(count()));
        if(!p.light)art(1137,900,117,72);
        else box(1145,908,100,55,"DIR");
        box(1295,908,184,55,t("Save","Сохранить"));
        for(int x:{771,1036,1463}){float y=x==1463?937:166;Path arrow;arrow.addTriangle(x-6,y-4,x+6,y-4,x,y+4);g.fillPath(arrow); } g.setColour(ink);label(message,32,978,1446,51,22,true);
    }
    void menu(int kind){
        PopupMenu m;
        StringArray list;
        auto* cfg=p.prefs.getUserSettings();
        if(kind==0){
            m.addSectionHeader(t("Language","Язык"));
            m.addItem(1,"RU",true,p.ru);m.addItem(2,"ENG",true,!p.ru);
            m.addSectionHeader(t("Theme","Тема"));
            m.addItem(3,t("Dark","Тёмная"),true,!p.light);m.addItem(4,t("Light","Светлая"),true,p.light);
            m.addSeparator();m.addItem(5,t("Open local file…","Открыть файл…"));
        }else{
            if(kind==1)list={"WAV","FLAC","MP3"};
            if(kind==2)list=p.format=="MP3"?StringArray{"128 kbps","192 kbps","320 kbps"}:StringArray{"16-bit","24-bit"};
            if(kind==3)list={t("Save selection","Сохранить отрезок"),t("Save full file","Сохранить файл целиком")};
            if(kind==4){
                list=StringArray::fromLines(cfg->getValue("history"));list.removeEmptyStrings();
                if(list.isEmpty())m.addItem(1,t("History is empty","История пуста"),false);
            }
            for(int i=0;i<list.size();i++)m.addItem(i+1,kind==4?File(list[i]).getFileName():list[i]);
        }
        m.setLookAndFeel(&skin);
        m.showMenuAsync(PopupMenu::Options().withDeletionCheck(*this),[this,kind,list,cfg](int id){
            if(!id)return;
            if(kind==0){
                if(id==5){open();return;}
                if(id<=2)p.ru=id==1;else p.light=id==4;
                cfg->setValue("ru",p.ru);cfg->setValue("light",p.light);cfg->saveIfNeeded();
                message.clear();theme();
            }else if(kind==4)loadFile(File(list[id-1]));
            else if(kind==3)save(id==2,false);
            else{
                ready=File();
                if(kind==1){p.format=list[id-1];p.quality=p.format=="MP3"?"320 kbps":"24-bit";}
                else p.quality=list[id-1];
                repaint();
            }
        });
    }
    void open(){
        chooser=std::make_unique<FileChooser>(t("Open","Открыть"),libraryDir());
        chooser->launchAsync(FileBrowserComponent::openMode|FileBrowserComponent::canSelectFiles,[this](const FileChooser& fc){
            if(fc.getResult().existsAsFile())loadFile(fc.getResult());
        });
    }
    void fetch(){
        if(job){job->signalThreadShouldExit();return;}
        if(field.getText().trim().isEmpty()){open();return;}
        job=std::make_unique<Job>();job->url=field.getText().trim();job->startThread();
    }
    void loadFile(File f){
        if(job)return;
        job=std::make_unique<Job>();job->input=f;job->startThread();
    }
    bool isInterestedInFileDrag(const StringArray& files)override{return files.size()==1;}
    void filesDropped(const StringArray& files,int,int)override{loadFile(File(files[0]));}
    void remember(File f){
        auto* cfg=p.prefs.getUserSettings();
        auto items=StringArray::fromLines(cfg->getValue("history"));
        items.removeString(f.getFullPathName());items.insert(0,f.getFullPathName());
        while(items.size()>12)items.remove(12);
        cfg->setValue("history",items.joinIntoString("\n"));cfg->saveIfNeeded();
    }
    void save(bool full,bool sending){
        if(!p.clip||job)return;
        drag=sending;
        if(sending&&readyFull==full&&ready.existsAsFile())return;
        ready=File();readyFull=full;
        job=std::make_unique<Job>();job->exporting=true;job->clip=p.clip;
        job->start=full?0:p.a.load();job->end=full?count():p.b.load();
        job->format=p.format;job->quality=p.quality;job->startThread();
    }
    void timerCallback()override{
        if(job){
            if(job->isThreadRunning()){
                message=job->exporting?t("Saving…","Сохранение…"):job->stage==2?t("Analysing…","Анализ…"):t("Loading…","Загрузка…");
                if(job->progress>0&&job->stage==1)message+=" "+String(int(100*job->progress))+"%";
            }else{
                message.clear();
                if(job->threadShouldExit())message=t("Cancelled","Отменено");
                else if(job->stage==3){
                    if(job->exporting){
                        ready=job->result;remember(ready);message=ready.getFullPathName();
                    }else{
                        p.install(job->clip);zoom=1;offset=0;ready=File();
                        if(p.clip->source.existsAsFile())remember(p.clip->source);
                        else {job.reset();save(true,false);return;}
                    }
                }else if(job->stage==-2)message=t("FFmpeg required","Требуется FFmpeg");
                else if(job->stage==-3)message=t("Install yt-dlp for this source","Для этого источника нужен yt-dlp");
                else message=t("Check file, HTTPS address or access","Проверьте файл, HTTPS-ссылку или доступ к источнику");
                job.reset();
            }
            repaint();
        }
        if(p.playing||wasPlaying)repaint();
        wasPlaying=p.playing;
    }
    bool wasPlaying=false;
    void mouseDown(const MouseEvent& e)override{
        float x=e.x/scale(),y=e.y/scale();
        mode=0;drag=false;
        if(y<70&&x>1300)menu(x>1390?0:4);
        else if(y>=74&&y<128&&x>1288)field.setText(SystemClipboard::getTextFromClipboard().trim());
        else if(y>=140&&y<194&&x>550){
            if(x<800)menu(1);else if(x<1065)menu(2);else if(x>=1135)fetch();
        }else if(y>375&&y<730){
            if(!p.clip){open();return;}
            int at=sampleAt(x);p.seek=at;p.head=at;
            if(y>=430){
                mode=1;anchor=at;
                if(std::abs(x-sx(p.a))<14)anchor=p.b;
                else if(std::abs(x-sx(p.b))<14)anchor=p.a;
            }
        }else if(y>745&&y<853){
            if(x<135&&p.clip)p.playing=!p.playing;
            else if(x>150&&x<305)p.loop=!p.loop;
            else if(x>870){mode=x<1184?2:3;mouseDrag(e);}
        }else if(y>900&&y<975){
            if(x<541)save(false,true);
            else if(x>580&&x<1095)save(true,true);
            else if(x>1140&&x<1250){libraryDir().createDirectory();libraryDir().startAsProcess();}
            else if(x>1290&&p.clip)menu(3);
        }
        repaint();
    }
    void mouseDoubleClick(const MouseEvent& e)override{
        if(e.y/scale()>430&&e.y/scale()<725){p.a=0;p.b=count();ready=File();repaint();}
    }
    void mouseUp(const MouseEvent&)override{mode=0;drag=false;}
    void mouseDrag(const MouseEvent& e)override{
        float x=e.x/scale();
        if(mode==1&&e.getDistanceFromDragStart()>2&&!job){
            int at=sampleAt(x);
            if(at!=anchor){p.a=jmin(at,anchor);p.b=jmax(at,anchor);p.seek=p.a.load();p.head=p.a.load();ready=File();}
        }
        if(mode==2)p.gain=jlimit(0.f,1.f,(x-887)/190);
        if(mode==3){
            zoom=1+31*jlimit(0.f,1.f,(x-1220)/231);
            offset=jlimit(0.f,1-1/zoom,float(p.head)/jmax(1,count())-.5f/zoom);
        }
        if(drag&&ready.existsAsFile()&&e.getDistanceFromDragStart()>4){
            drag=false;DragAndDropContainer::performExternalDragDropOfFiles({ready.getFullPathName()},false,this);
        }
        repaint();
    }
};
AudioProcessorEditor* Fetch::createEditor(){return new Panel(*this);}
AudioProcessor* JUCE_CALLTYPE createPluginFilter(){return new Fetch();}


