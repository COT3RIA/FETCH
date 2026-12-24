#include "Fetch.cpp"
int main(){
    ScopedJuceInitialiser_GUI gui;
    Fetch processor;
    processor.prepareToPlay(48000,512);
    Panel panel(processor);
    panel.setSize(1060,727);
    TemporaryFile test(".wav");
    AudioBuffer<float> silent(1,48000);
    silent.clear();
    WavAudioFormat wav;
    std::unique_ptr<AudioFormatWriter> out(wav.createWriterFor(test.getFile().createOutputStream().release(),48000,1,16,{},0));
    if(!out || !out->writeFromAudioSampleBuffer(silent,0,48000))return 1;
    out.reset();
    Job j;j.input=test.getFile();
    if(!j.process() || j.clip->data.getNumSamples()!=48000)return 2;
    j.clip->title="FETCH TEST";j.clip->key="F# minor";
    processor.install(j.clip);
    processor.a=12000;processor.b=36000;
    for(bool ru:{true,false}){
        processor.ru=ru;panel.theme();
        if(panel.t("KEY","ТОНАЛЬНОСТЬ")!=(ru?"ТОНАЛЬНОСТЬ":"KEY") || processor.clip->key!="F# minor" || processor.format!="WAV")return 3;
        auto snap=panel.createComponentSnapshot(panel.getLocalBounds());
        FileOutputStream stream(File::getCurrentWorkingDirectory().getChildFile(ru?"RU.png":"ENG.png"));
        stream.setPosition(0);stream.truncate();
        if(!PNGImageFormat().writeImageToStream(snap,stream))return 4;
    }
    for(String fmt:{"WAV","FLAC","MP3"}){
        if(fmt!="WAV"&&!tool("ffmpeg").existsAsFile())continue;
        Job ex;ex.exporting=true;ex.clip=j.clip;ex.start=12000;ex.end=36000;
        ex.format=fmt;ex.quality=fmt=="MP3"?"320 kbps":"24-bit";
        ex.destination=File::getCurrentWorkingDirectory();
        if(!ex.process())return 6;
        Job check;check.input=ex.result;
        if(!check.process()||std::abs(check.clip->data.getNumSamples()-24000)>2400)return 7;
        ex.result.deleteFile();
    }
    MidiBuffer midi;processor.playing=true;
    processor.processBlock(silent,midi);
    return processor.playing?5:0;
}


