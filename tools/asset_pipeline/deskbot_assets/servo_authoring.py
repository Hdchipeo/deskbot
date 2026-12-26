"""Author/validate the library50 servo arrival cues (source JSON, never NVS)."""
import json, math
from pathlib import Path
ROOT=Path(__file__).resolve().parents[3]
PROFILES={'gentle':(50,180),'expressive':(75,280),'tracking':(60,200),'music':(65,240),'none':(0,0),'quiet':(0,0)}
# Fractions of each authored legacy scene; each row is arrival time, pan, tilt, cue ID.
SHORT={
'greet_hello':[(0,0,0,'prepare'),(.25,9,3,'wave.begin'),(.50,-6,4,'wave.peak'),(.72,0,-3,'greet.nod'),(1,0,0,'recover')],
'say_goodbye':[(0,0,0,'prepare'),(.25,-8,3,'wave.begin'),(.50,8,3,'wave.peak'),(.75,0,-4,'farewell.nod'),(1,0,0,'recover')],
'agree_yes':[(0,0,0,'prepare'),(.25,0,5,'like.hold'),(1.9/4.8,0,-7,'nod.1'),(2.6/4.8,0,5,'nod.reset'),(3.3/4.8,0,-7,'nod.2'),(4.05/4.8,0,2,'hand.lower'),(1,0,0,'recover')],
'disagree_no':[(0,0,0,'prepare'),(1/6,10,0,'refuse.right'),(2/6,-10,0,'refuse.left'),(.5,8,0,'refuse.right2'),(4/6,-8,0,'refuse.left2'),(.88,0,0,'settle'),(1,0,0,'hold')],
'listen_attentive':[],
'think_deep':[(0,0,0,'prepare'),(.25,10,7,'think.look'),(.55,10,7,'think.hold'),(.78,-6,4,'think.consider'),(1,0,0,'answer.ready')],
'curious_ask':[(0,0,0,'prepare'),(.3,9,5,'question.look'),(.55,9,5,'question.hold'),(.78,-5,2,'question.consider'),(1,0,0,'recover')],
'explain_search':[(0,0,0,'prepare'),(.23,-10,-4,'search.start'),(.52,10,-4,'search.scan'),(.78,0,3,'result.show'),(1,0,0,'recover')],
'explain_tech':[(0,0,0,'prepare'),(.25,-7,2,'explain.step1'),(.55,7,3,'explain.step2'),(.78,0,-3,'conclude.nod'),(1,0,0,'recover')],
'eureka_idea':[(0,0,0,'prepare'),(.10,0,0,'think'),(.30,12,9,'bulb.appear'),(.60,12,9,'idea.realize'),(1,0,0,'idea.share')],
'comfort_empathy':[(0,0,0,'prepare'),(.3,5,-5,'comfort.attend'),(.65,5,-5,'comfort.hold'),(.82,0,-2,'reassure'),(1,0,0,'recover')],
'motivate_cheer':[(0,0,0,'prepare'),(.22,0,-2,'cheer.prepare'),(.5,6,7,'cheer.raise'),(.76,0,3,'cheer.confirm'),(1,0,0,'recover')],
'tell_joke':[(0,0,0,'prepare'),(.25,-7,2,'joke.setup'),(.55,-7,2,'joke.pause'),(.78,5,5,'joke.punchline'),(1,0,0,'recover')],
'celebrate_win':[(0,0,0,'prepare'),(.20,0,2,'clap.open'),(1.70/4.8,0,-2,'clap.contact.primary'),(2.42/4.8,0,3,'clap.open2'),(3.14/4.8,0,-2,'clap.contact2'),(4.05/4.8,0,1,'clap.end'),(1,0,0,'recover')],
'apologize_oops':[(0,0,0,'prepare'),(.35,0,-8,'sorry.bow'),(.63,0,-8,'sorry.hold'),(.83,4,-3,'sorry.recover'),(1,0,0,'recover')],
'morning_wakeup':[(0,0,0,'prepare'),(.22,0,-8,'wake.stir'),(.5,0,9,'eyes.open'),(.73,7,5,'stretch.peak'),(1,0,0,'recover')],
'drink_water':[(0,0,0,'prepare'),(.22,5,-5,'cup.lift'),(.45,5,-8,'sip.contact'),(.65,5,-8,'sip.hold'),(.82,0,3,'cup.offer'),(1,0,0,'recover')],
'stretch_break':[(0,0,0,'prepare'),(.22,-14,2,'stretch.left'),(.40,0,4,'stretch.center'),(.62,14,2,'stretch.right'),(.80,0,8,'stretch.up'),(1,0,0,'recover')],
'pomodoro_focus':[(0,0,0,'prepare'),(.3,0,-5,'focus.begin'),(.65,0,-5,'focus.hold'),(1,0,-5,'focus.loop')],
'battery_charge':[(0,0,0,'prepare'),(.25,2,3,'charge.detect'),(.5,0,-2,'charge.confirm'),(.72,0,0,'settle'),(1,0,0,'hold')],
'weather_rainy':[(0,0,0,'prepare'),(.20,-6,3,'rain.notice'),(.45,0,7,'umbrella.raise'),(.72,0,5,'shelter.hold'),(1,0,5,'shelter.loop')],
'weather_sunny':[(0,0,0,'prepare'),(.22,11,8,'sun.notice'),(.45,0,3,'glasses.put_on'),(.68,-4,2,'fan.begin'),(1,0,3,'relief.loop')],
'game_coin_flip':[(0,0,0,'prepare'),(.12,4,-4,'coin.prepare'),(.22,4,-4,'coin.release'),(.46,4,8,'coin.apex'),(.70,4,-4,'coin.catch'),(.84,0,3,'result.show'),(1,0,0,'recover')],
'game_dice_roll':[(0,0,0,'prepare'),(.12,3,-3,'dice.shake'),(.22,-3,-3,'dice.shake2'),(.30,0,4,'dice.release'),(.50,4,2,'dice.flight'),(.70,4,-8,'dice.land'),(.86,0,-3,'dice.settle'),(1,0,0,'recover')],
'game_rps_play':[(0,0,0,'prepare'),(.045,0,-1.5,'rps.count1'),(.09,0,1.5,'rps.up1'),(.135,0,-1.5,'rps.count2'),(.18,0,1.5,'rps.up2'),(.225,0,-1.5,'rps.count3'),(.27,0,2,'rps.reveal'),(.63,0,2,'rps.hold'),(.83,3,4,'rps.result'),(1,0,0,'recover')],
'game_peekaboo':[(0,0,0,'prepare'),(.25,0,-5,'peek.cover'),(.50,0,-5,'peek.pause'),(.70,0,7,'peek.reveal'),(1,0,0,'recover')],
'game_pet_play':[(0,0,0,'prepare'),(.22,-15,-6,'pet.enter'),(.48,0,-4,'pet.greet'),(.73,15,-5,'pet.turn'),(1,0,0,'pet.exit')],
'emo_love_mode':[(0,0,0,'prepare'),(.25,5,2,'kiss.hand_to_lip'),(.48,5,2,'kiss.hold'),(.68,6,5,'kiss.release'),(.85,0,2,'heart.send'),(1,0,0,'recover')],
'emo_cool_swagger':[(0,0,0,'prepare'),(.25,-10,6,'glasses.adjust'),(.5,-10,6,'cool.pose'),(.76,8,4,'cool.point'),(1,0,0,'recover')],
'emo_scared_spook':[(0,0,0,'prepare'),(.20,10,10,'scare.react'),(.4,-10,7,'scare.locate'),(.7,0,3,'scare.recover'),(1,0,0,'recover')],
'emo_silly_goof':[(0,0,0,'prepare'),(.25,9,3,'silly.point_eye'),(.50,9,3,'silly.hold'),(.73,-5,4,'silly.wink'),(1,0,0,'recover')],
'mus_lofi_study':[(0,0,0,'bar'),(.25,5,2,'phrase.left'),(.5,0,-2,'bar.nod'),(.75,-5,2,'phrase.right'),(1,0,0,'seam')],
'mus_acoustic':[(0,0,0,'prepare'),(.25,-7,-3,'guitar.fret'),(.50,0,4,'guitar.strum'),(.75,7,-2,'guitar.chord_change'),(1,0,0,'seam')],
'mus_edm_rave':[(0,0,0,'prepare'),(.25,-10,4,'dj.scratch'),(.5,0,-4,'music.bar'),(.75,10,5,'dj.fader'),(1,0,0,'seam')],
'mus_synthwave':[(0,0,0,'prepare'),(.25,-9,-3,'synth.phrase'),(.5,0,4,'music.bar'),(.75,9,-3,'synth.register_change'),(1,0,0,'seam')],
'hol_tet_vn':[(0,0,0,'prepare'),(.25,0,-6,'tet.greet'),(.5,6,4,'envelope.offer'),(.78,0,2,'tet.wish'),(1,0,2,'tet.loop_hold')],
'hol_mid_autumn':[(0,0,0,'prepare'),(.25,8,7,'lantern.lift'),(.5,-8,6,'lantern.swing'),(.75,7,5,'lantern.offer'),(1,0,4,'lantern.loop_hold')],
'hol_christmas':[(0,0,0,'prepare'),(.27,0,-7,'gift.open'),(.55,5,7,'gift.reveal'),(.78,0,3,'gift.share'),(1,0,3,'gift.loop_hold')],
'hol_halloween':[(0,0,0,'prepare'),(.25,0,-5,'pumpkin.show'),(.5,-13,8,'bat.pass'),(.75,12,5,'ghost.peek'),(1,0,2,'halloween.loop_hold')],
'pixel_pet_parade':[],
}
LONG={
'act_breakfast':[(0,0,0,'prepare'),(2,3,-4,'cup.lift'),(5,3,-8,'tea.sip'),(14,3,-8,'sip.hold'),(17,-7,-4,'bread.take'),(22,-4,-7,'bread.bite'),(27,-4,-3,'chew'),(29,4,-6,'tea.resip'),(35,4,-6,'sip.hold2'),(38,4,-8,'tea.final_sip'),(42,0,3,'content'),(44,0,0,'props.lower'),(48,0,0,'recover')],
'act_bartender':[(0,0,0,'prepare'),(1.5,-8,5,'bottle.lift'),(3,-10,-5,'pour.begin'),(9,-10,-5,'pour.end'),(12,5,-3,'bottle.adjust'),(18,-10,-5,'pour.second'),(24,-10,-5,'pour.hold'),(27,4,-3,'pour.finish'),(34,0,5,'glass.offer'),(41,0,5,'glass.hold'),(44,0,0,'props.lower'),(48,0,0,'recover')],
'act_fishing':[(0,0,0,'prepare'),(2,-12,5,'cast.release'),(5,12,-7,'float.wait'),(10,12,-7,'wait.hold'),(12,12,9,'line.tension'),(18,5,6,'reel'),(22,5,9,'fish.rise'),(26,8,4,'fish.watch'),(32,8,4,'fish.hold'),(36,8,-8,'fish.release'),(42,0,2,'relax'),(44,0,0,'rod.lower'),(48,0,0,'recover')],
'act_camping':[(0,0,0,'prepare'),(4,0,-5,'hands.rub'),(7,0,-8,'fire.light'),(11,-6,-6,'hands.warm'),(19,6,-6,'hands.turn'),(24,0,-6,'warm.hold'),(26,-7,-5,'skewer.place'),(31,7,-4,'skewer.turn'),(38,0,5,'food.offer'),(43,0,3,'food.hold'),(44,0,0,'stove.close'),(48,0,0,'recover')],
'act_gaming':[(0,0,0,'prepare'),(4,0,-4,'game.play'),(12,-12,-3,'game.dodge.left'),(17,12,-3,'game.dodge.right'),(22,-10,-4,'game.intense'),(27,-10,-4,'game.hold'),(28,-10,-4,'caught.freeze'),(30,-16,4,'caught.look'),(34,-16,4,'caught.hold'),(35,0,-3,'game.resume'),(36,0,7,'game.win'),(42,0,3,'win.hold'),(44,0,0,'controller.lower'),(48,0,0,'recover')],
'act_read_work':[(0,0,0,'prepare'),(2,-9,-8,'book.read'),(4,8,-8,'book.line_end'),(5,8,-7,'page.turn'),(8,-8,-8,'book.read2'),(12,8,-8,'line.end2'),(13,-9,-7,'paper.read'),(18,9,-7,'paper.line_end'),(20,0,-4,'page.close'),(23,0,-8,'keyboard.enter'),(30,-3,-8,'typing.phrase'),(34,3,-8,'typing.phrase2'),(37,0,2,'result.review'),(42,0,2,'review.hold'),(44,0,0,'keyboard.close'),(48,0,0,'recover')],
'act_painting':[(0,0,0,'prepare'),(3,12,6,'brush.touch'),(8,-12,6,'stroke.star'),(14,-12,-6,'stroke.mountain'),(22,12,-6,'stroke.finish'),(23,12,-6,'brush.lift'),(27,0,1,'artwork.watch'),(34,0,7,'artwork.reveal'),(41,0,5,'proud.hold'),(44,0,-4,'brush.lower'),(46,0,0,'bow.recover'),(48,0,0,'recover')],
'act_sleep_poke':[(0,0,0,'prepare'),(3,0,-9,'sleep.begin'),(6,0,-11,'sleep.breathe'),(9,0,-9,'sleep.hold'),(10,0,-9,'poke.notice'),(11.4,-10,8,'poke.wake'),(14,-13,2,'poke.locate'),(17,-13,2,'protest.hold'),(26,-13,2,'protest.wait'),(28,0,-4,'eyes.rub'),(34,0,-4,'rub.hold'),(38,0,-9,'sleep.resume'),(43,0,-9,'sleep.hold2'),(46,0,0,'props.lower'),(48,0,0,'recover')],
'act_birthday':[(0,0,0,'prepare'),(4,0,-4,'cake.raise'),(6,0,-5,'candle.watch'),(14,0,2,'blow.prepare'),(20,0,2,'breath.hold'),(21,0,-7,'blow.begin'),(25,0,-7,'candle.out'),(29,0,5,'happy'),(34,0,6,'cake.offer'),(41,0,6,'cake.hold'),(44,0,0,'cake.lower'),(48,0,0,'recover')],
'act_magic':[(0,0,0,'prepare'),(5,-13,5,'wand.arc.start'),(10,13,8,'wand.arc.end'),(13,8,9,'balloon.appear'),(19,-9,8,'balloon.watch'),(27,8,8,'balloon.watch2'),(30,8,8,'balloon.pop'),(31.2,-8,10,'pop.react'),(33,-8,10,'magic.pause'),(36,0,5,'star.reveal'),(42,0,4,'star.hold'),(44,0,-6,'magic.bow'),(47,0,0,'bow.recover'),(48,0,0,'recover')],
}
def validate(plan, duration):
    assert plan['duration_ms']==duration
    keys=plan['cues']; assert plan['policy'] in ('track','hold','quiet')
    if plan['policy']!='track': assert not keys; return
    assert keys and keys[0]['at_ms']==0 and keys[-1]['at_ms']==duration
    for a,b in zip(keys,keys[1:]):
        dt=(b['at_ms']-a['at_ms'])/1000; assert dt>0
        delta=max(abs(b['pan_deg']-a['pan_deg']),abs(b['tilt_deg']-a['tilt_deg']))
        assert 1.875*delta/dt <= plan['max_vel_dps']+.01
        assert 5.774*delta/dt**2 <= plan['max_acc_dps2']+.01
    assert all(abs(k['pan_deg'])<=22 and abs(k['tilt_deg'])<=12 for k in keys)
def author():
    import csv
    matrix={r['canonical_id']:r for r in csv.DictReader((ROOT/'docs/servo-scenario-matrix.csv').open())}
    entries=json.loads((ROOT/'scenarios/catalog.library50.json').read_text())['entries']
    for e in entries:
        path=ROOT/e['source'];sc=json.loads(path.read_text());m=matrix[e['canonical_id']];profile=m['profile'];v,a=PROFILES[profile]
        source=LONG[e['canonical_id']] if e['origin']=='new_rig' else SHORT[e['family']]
        keys=[{'at_ms':round(t*(1000 if e['origin']=='new_rig' else sc['duration_ms'])),'pan_deg':pan,'tilt_deg':tilt,'event':cue} for t,pan,tilt,cue in source]
        # Fixed author times: if a fast cue exceeds the profile, reduce neck amplitude,
        # never slow the prop or compress the timeline. Eyes retain the full visual action.
        scale=1.0
        for x,y in zip(keys,keys[1:]):
            dt=(y['at_ms']-x['at_ms'])/1000;d=max(abs(y['pan_deg']-x['pan_deg']),abs(y['tilt_deg']-x['tilt_deg']))
            if d:scale=min(scale,v*dt/(1.875*d),a*dt*dt/(5.774*d))
        if scale<1:
            scale*=.95
            for k in keys:k['pan_deg']=round(k['pan_deg']*scale,4);k['tilt_deg']=round(k['tilt_deg']*scale,4)
        hold_loop=sc.get('loop',False) and profile!='music'
        plan={'version':1,'policy':'quiet' if profile=='quiet' else 'hold' if profile=='none' else 'track','profile':profile,'max_vel_dps':v,'max_acc_dps2':a,'duration_ms':sc['duration_ms'],'music':profile=='music','hold_loop':hold_loop,'amplitude_scale':round(scale,5),'cues':keys}
        validate(plan,sc['duration_ms']);sc['servo_plan']=plan
        path.write_text(json.dumps(sc,ensure_ascii=False,indent=2)+'\n')
        print(e['canonical_id'],len(keys),'scale',round(scale,3))
if __name__=='__main__':author()
