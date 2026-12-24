#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
using namespace juce;

struct Clip {
    AudioBuffer<float> data;
    double rate=44100;
    String title,key="-",tempo="-";
    File source;
    std::vector<float> peaks;

    void analyse() {
        const int n=data.getNumSamples(), hop=256;
        dsp::FFT fft(12);
        dsp::WindowingFunction<float> window(4096,dsp::WindowingFunction<float>::hann);
        double chroma[12]={};
        std::vector<double> onset;
        float last=0;
        for(int i=0;i<n;i+=hop){
            float peak=0;
            for(int c=0;c<data.getNumChannels();++c)
                peak=jmax(peak,data.getMagnitude(c,i,jmin(hop,n-i)));
            peaks.push_back(peak);
            if(i>rate*120) continue;
            onset.push_back(jmax(0.f,peak-last));
            last=peak;
            if(i%8192 || i+4096>n) continue;
            float bins[8192]={};
            for(int j=0;j<4096;++j) bins[j]=data.getSample(0,i+j);
            window.multiplyWithWindowingTable(bins,4096);
            fft.performFrequencyOnlyForwardTransform(bins);
            for(int k=2;k<2047;k++){
                double hz=k*rate/4096;
                if(hz<55 || hz>1800 || bins[k]<=bins[k-1] || bins[k]<=bins[k+1]) continue;
                int note=roundToInt(69+12*std::log2(hz/440));
                chroma[note%12]+=bins[k];
            }
        }
        double best=0;
        for(int lag=int(rate*60/(190*hop));lag<=rate*60/(68*hop) && lag*4<(int)onset.size();++lag){
            double score=0;
            for(int i=lag;i<(int)onset.size();++i) score+=onset[i]*onset[i-lag];
            if(score>best){best=score;tempo=String(roundToInt(60*rate/(lag*hop)));}
        }
        const double profiles[][12]={{6.35,2.23,3.48,2.33,4.38,4.09,2.52,5.19,2.39,3.66,2.29,2.88},
            {6.33,2.68,3.52,5.38,2.6,3.53,2.54,4.75,3.98,2.69,3.34,3.17}};
        const char* names[]={"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
        best=0;
        for(int m=0;m<2;m++) for(int root=0;root<12;root++){
            double score=0;
            for(int j=0;j<12;j++) score+=chroma[(root+j)%12]*(profiles[m][j]-(m?3.709:3.482))/(m?3.99:4.38);
            if(score>best){best=score;key=String(names[root])+(m?" minor":" major");}
        }
    }
};

inline File libraryDir(){
    return File::getSpecialLocation(File::userMusicDirectory).getChildFile("COTERIA/FETCH");
}
inline File tool(String name){
   #if JUCE_WINDOWS
    name+=".exe";
   #endif
    for(auto dir:{File::getSpecialLocation(File::currentApplicationFile).getParentDirectory(),
                  File::getSpecialLocation(File::userApplicationDataDirectory).getChildFile("COTERIA/FETCH/bin"),
                 #if JUCE_WINDOWS
                  File("C:/ffmpeg/bin")
                 #else
                  File("/opt/homebrew/bin"),File("/usr/local/bin"),File("/usr/bin")
                 #endif
                  }){
        auto f=dir.getChildFile(name);
        if(f.existsAsFile()) return f;
    }
    return {};
}

struct Job : Thread {
    Job():Thread("FETCH IO"){}
    ~Job() override {signalThreadShouldExit();waitForThreadToExit(-1);}
    String url,format="WAV",quality="24-bit";
    File input,result,destination;
    std::shared_ptr<Clip> clip;
    int start=0,end=0;
    bool exporting=false;
    std::atomic<int> stage{1};
    std::atomic<float> progress{0};
    bool execute(StringArray args){
        ChildProcess p;
        if(!p.start(args,0)) return false;
        while(p.isRunning()){
            if(threadShouldExit()){p.kill();return false;}
            wait(40);
        }
        return p.getExitCode()==0;
    }
    bool process(){
        auto dir=destination==File()?libraryDir():destination;
        if(exporting && dir.createDirectory().failed())return false;
        auto ff=tool("ffmpeg");
        if(exporting){
            TemporaryFile tmp(".wav");
            WavAudioFormat wav;
            std::unique_ptr<AudioFormatWriter> out(wav.createWriterFor(tmp.getFile().createOutputStream().release(),
                clip->rate,clip->data.getNumChannels(),quality=="16-bit"?16:24,{},0));
            if(!out || !out->writeFromAudioSampleBuffer(clip->data,start,end-start))return false;
            out.reset();
            auto name=File::createLegalFileName(clip->title.substring(0,90))+(end-start==clip->data.getNumSamples()?"":"-clip");
            result=dir.getNonexistentChildFile(name,"."+format.toLowerCase(),false);
            if(format=="WAV")return tmp.getFile().copyFileTo(result);
            if(!ff.existsAsFile()){stage=-2;return false;}
            StringArray args{ff.getFullPathName(),"-nostdin","-n","-i",tmp.getFile().getFullPathName()};
            if(format=="MP3"){args.add("-b:a");args.add(quality.upToFirstOccurrenceOf(" ",false,false)+"k");}
            args.add(result.getFullPathName());
            if(execute(args))return true;
            result.deleteFile();return false;
        }
        clip=std::make_shared<Clip>();
        TemporaryFile raw(".media"),decoded(".wav");
        if(url.isNotEmpty()){
            URL link(url);
            if(link.getScheme()!="https" || url.containsAnyOf("\r\n\""))return false;
            auto host=link.getDomain().toLowerCase();
            bool social=false;
            for(String site:{"youtube.com","youtu.be","soundcloud.com","instagram.com","tiktok.com"})
                social|=host==site || host.endsWith("."+site);
            clip->title=File::createLegalFileName(URL::removeEscapeChars(link.getFileName())).upToLastOccurrenceOf(".",false,false);
            if(clip->title.isEmpty())clip->title="Fetch";
            input=raw.getFile();
            if(social){
                auto dl=tool("yt-dlp");
                if(!dl.existsAsFile()){stage=-3;return false;}
                if(!execute({dl.getFullPathName(),"--ignore-config","--no-playlist","--no-part","--max-filesize","512M","-f","bestaudio/best","-o",input.getFullPathName(),"--",url}))return false;
            }else{
                auto stream=link.createInputStream(URL::InputStreamOptions(URL::ParameterHandling::inAddress).withConnectionTimeoutMs(8000));
                if(!stream)return false;
                FileOutputStream dst(input);
                char block[32768];
                while(!stream->isExhausted()){
                    if(threadShouldExit())return false;
                    int count=stream->read(block,sizeof block);
                    if(count<=0)break;
                    if(!dst.write(block,count)||dst.getPosition()>512*1024*1024)return false;
                    if(stream->getTotalLength()>0)progress=float(dst.getPosition())/stream->getTotalLength();
                }
                dst.flush();
            }
        }else clip->title=input.getFileNameWithoutExtension();
        stage=2;
        AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<AudioFormatReader> r(fm.createReaderFor(input.createInputStream()));
        if(!r){
            if(!ff.existsAsFile()){stage=-2;return false;}
            if(!execute({ff.getFullPathName(),"-nostdin","-protocol_whitelist","file","-format_whitelist","mov,matroska,webm,ogg,mp3,aac,flac,wav,mpegts,asf,avi","-i",input.getFullPathName(),"-vn","-ac","2","-c:a","pcm_s24le","-fs","512M",decoded.getFile().getFullPathName()}))return false;
            r.reset(fm.createReaderFor(decoded.getFile()));
        }
        if(!r || r->lengthInSamples<2 || r->lengthInSamples>60000000 || r->sampleRate<8000 || !r->numChannels)return false;
        clip->rate=r->sampleRate;
        clip->data.setSize(jmin(2,(int)r->numChannels),(int)r->lengthInSamples);
        if(!r->read(&clip->data,0,clip->data.getNumSamples(),0,true,true))return false;
        clip->analyse();
        clip->source=url.isEmpty()?input:File();
        return true;
    }
    void run() override {if(process())stage=3;else if(stage>0)stage=-1;}
};


