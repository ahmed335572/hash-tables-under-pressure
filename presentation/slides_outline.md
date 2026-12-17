Hash Tables Under Pressure
Team Nexora
Presentation Duration: 10 Minutes + 5 Minutes Q&A

Speaker 1 - Youssef Mohamed Mohamed Moselem Ayoub
Topic: The Problem and Research Question
Time: 0:00 - 2:00
Slide 1 - Title
Hash Tables Under Pressure
Slide 2 - Research Question
High load, skewed lookups and insert/delete churn. Which hash table performs best?
السلام عليكم، إحنا فريق Nexora. الـ Hash Table في أغلب المقارنات بتتقاس وهي لسه مبنية جديد، لكن البرامج الحقيقية بتفضل تمسح وتضيف. فسؤالنا: الـ Tables بتقارن ببعض إزاي لما تبقى مليانة، والبحث متركز على مفاتيح قليلة (Skew)، وبعدين يحصل Churn، يعني مسح وإدخال كتير مع ثبات عدد العناصر؟

Speaker 2 - Mohamed Kamel Abdallah Labib
Topic: Algorithms
Time: 2:00 - 4:00
Slide 3 - Six Designs
Chaining
Linear Probing with Tombstones
Linear Probing with Backward-Shift Deletion
Robin Hood
Swiss Table
Cuckoo Hashing
Slide 4 - Library Baselines
std::unordered_map
Abseil
tsl::robin_map
libcuckoo (1 thread)
الـ Chaining بيعمل List لكل Bucket. الـ Linear Probing بيدوّر على الخانة اللي بعدها، وعند المسح إما يسيب علامة Tombstone أو يرجّع العناصر لورا (Backward Shift). Robin Hood بيوزّع مسافات البحث بالعدل. Swiss بيفحص 16 خانة مرة واحدة بتعليمات SIMD. وCuckoo لكل مفتاح مكانين بس. وقارنّاهم بأربع مكتبات بنفس الـ Hash Function.

Speaker 3 - Mahmoud Karam Abdelfattah Mohamed Fayed
Topic: Experimental Design
Time: 4:00 - 6:00
Slide 5 - Workload
2^19 Slots
Load Factors: 0.5 - 0.85
Uniform and Zipf Distributions
Hit Rates: 100%, 50%, 0%
Churn Cycles: 0 - 20
Key Types: Integers, English and Arabic Titles
Slide 6 - Experimental Rigor
Differential Tests
1 Warm-up + 5 Repetitions
Identical Traces
Wilcoxon + Holm Correction
قبل أي قياس الكود لازم يعدّي اختبارات مقارنة بـ std::unordered_map. العمليات بتتولّد قبل التوقيت وكل Table بياخد نفس الـ Trace. بنعمل Warm-up وخمس تكرارات وناخد الـ Median، وبنستخدم اختبار Wilcoxon مع تصحيح Holm عشان منقولش إن في فرق وهو صدفة.

Speaker 4 - Ahmed Elshahat Hammad Abdelrahman
Topic: Results
Time: 6:00 - 8:00
Slide 7 - Geometric Means (ns)
Fresh Lookup:
Abseil: 47.56
Swiss: 47.87
Churn Lookup:
Abseil: 54.29
Swiss: 61.35
Insert:
Swiss: 108.43
Erase:
Linear Probing with Tombstones: 90.56
Slide 8 - Churn and Tail Latency
Figure: churn_u64_uniform_85
Linear Probing with Backward-Shift Deletion:
P99 Delete Latency: Approximately 2167 ns
Slide 9 - SIMD Ablation
SSE2 / Scalar Time = 0.516
192 out of 192 instances
على الجداول الجديدة Abseil وSwiss بتاعنا في الصدارة والفرق بينهم صغير جدًا. في تجربة الـ Churn، Abseil كان متوسطه 54 نانو وبتاعنا 61. خلوا بالكم إن متوسط الـ Churn على حالات مختلفة عن الـ Static، فمبنطرحش الرقمين من بعض. أسرع Insert كان Swiss، وأسرع مسح Linear Probing بالـ Tombstones. والـ Backshift كان عنده ذيل تأخير كبير في المسح. ولما شلنا SIMD من Swiss الوقت بقى تقريبًا الضعف.

Speaker 5 - Fares Mohamed Elazazy Elsayed
Topic: Analysis and Conclusion
Time: 8:00 - 10:00
Slide 10 - Why? Understanding Probe Counts
Swiss:
Successful Lookup: Approximately 1.01 - 1.02 Groups
Cuckoo:
Unsuccessful Lookup: Approximately 2.0 Buckets
Linear Probing:
Unsuccessful Lookup: 6.11 - 6.34 Slots
Theoretical Prediction: 6.06
Slide 11 - Limitations and Conclusion
Single Laptop
Single Thread
No Hardware Cache Counters
No Universal Winner
عدد المحاولات بيفسّر جزء من الصورة. Swiss غالبًا بيلاقي المفتاح من أول Group. وLinear Probing في البحث الفاشل عند حمل 0.7 قرّب جدًا من تقدير Knuth النظري. الخلاصة إن مفيش فايز واحد: الاختيار بيعتمد على نوع العمليات. وحدود الدراسة إنها على لابتوب واحد وThread واحد ومن غير قياس Cache Misses. شكرًا.

Expected Questions and Answers
1. Why Wilcoxon instead of a t-test?
لأنه مش بيفترض توزيع طبيعي، وبنقارن نفس الحالات في أزواج على Log الوقت.
1. Why Holm correction?
بنعمل مقارنات كتير، فاحتمال ظهور فرق كاذب بيزيد. Holm بيتحكم فيه وبيكون أقوى من Bonferroni.
1. Why compare instances instead of repetitions?
خمس تكرارات مستحيل تدّي P أقل من 0.0625 في اختبار Two-sided.
1. Is Abseil statistically faster than Swiss?
افتح Table 6 وقول النتيجة الموجودة فيها. فرق 0.3 نانو في الـ Static صغير عمليًا حتى لو طلع Significant.
1. Why is Backward-Shift slow during deletion?
لأنه بيلف على باقي الـ Cluster ويعيد Hash لكل مفتاح. ده تفسير من الكود، ومعزلناهوش بتجربة.
1. Is the libcuckoo comparison completely fair?
مش تمامًا، لأنه مصمم للتعامل مع Threads كتير، فبيدفع تكلفة Locks حتى مع Thread واحد.
1. Can probe counts be compared directly between hash tables?
لأ، لأن وحدة القياس مختلفة. ممكن تكون Slot أو Group أو Bucket.
1. What happens if all keys collide?
Open Addressing وChaining ممكن يوصلوا إلى O(n). أما Cuckoo فقد لا يجد مكانًا مناسبًا ويحتاج إلى إعادة البناء أو قد يفشل.
1. How did you ensure correctness?
استخدمنا Differential Tests وInvariants واختبرنا حالات كتير من الحذف والتصادم.
1. How did you use AI?
استخدمنا Claude من Anthropic وGemini من Google للمساعدة في كتابة النسخ الأولى من الكود والسكربتات وتحرير مسودة الورقة. أما التجارب والقياسات فإحنا اللي شغلناها على جهازنا.
