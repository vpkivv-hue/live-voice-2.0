# इंस्टॉल और टेस्ट गाइड
## APK बनाना
1. अपडेटेड फ़ाइलें GitHub रिपॉज़िटरी में डालें और commit करें।
2. Actions > Android APK सफल होने पर vipins-live-voice-apk डाउनलोड करके अनज़िप करें।
3. पुराना ऐप हो तो हटाएँ, फिर app-debug.apk इंस्टॉल करें।
## टेस्ट
1. Grenaro रिसीवर USB-C में, F&D का AUX फ़ोन के 3.5mm जैक में लगाएँ।
2. Devices टैब: "USB microphone: DETECTED" और सही Input/Output देखें।
3. स्पीकर धीमा रखें, MIC ON दबाएँ, अनुमति दें।
4. Live टैब में "USB mic confirmed by Android" देखें। रिसीवर वाले माइक पर बोलें और फ़ोन के माइक को थपथपाएँ: मीटर केवल बोलने पर ज़्यादा हिलना चाहिए।
5. हर preset और slider आज़माएँ। रिसीवर निकालने पर ऐप रुकना चाहिए।
6. कॉल आने पर ऑडियो रुकना चाहिए।
7. 30 मिनट चलाकर dropouts की संख्या लिखें।
## नोट
स्क्रीन ऑफ़/लॉक पर चलने के लिए (Poco): Settings > Apps > Vipin's Live Voice > Battery saver > No restrictions, और Autostart चालू करें। Recent apps से ऐप को swipe करके बंद न करें।
टेस्ट: MIC ON करके फ़ोन लॉक करें और 10 मिनट बोलें। Notification के STOP MIC से बंद करें।
Bluetooth: Devices टैब में खुद चुनें; आवाज़ में देरी होगी।

रिकॉर्डिंग: MIC ON करें, फिर RECORD VOICE दबाएँ। केवल रिकॉर्ड करना हो तो Mute speaker चालू करें। फ़ाइल Music/VipinLiveVoice में WAV के रूप में सेव होगी (लगभग 340 MB प्रति घंटा)। MIC बंद करने से पहले STOP RECORDING दबाएँ।
