# Hash Tables Under Pressure — Team Nexora (10 min + 5 Q&A)

5 متحدثين × دقيقتين. اكتب اسم كل واحد على جزئه. الـ script بالعربي، والسلايدات بالإنجليزي.

## المتحدث 1: المشكلة والسؤال (0:00–2:00)
**Slide 1 — Title:** Hash Tables Under Pressure
**Slide 2 — Question:** high load + skewed lookups + insert/delete churn. Which table holds up?

> السلام عليكم، إحنا فريق Nexora. الـ hash table في أغلب المقارنات بتتقاس وهي لسه مبنية جديد، لكن البرامج الحقيقية بتفضل تمسح وتضيف. فسؤالنا: الـ tables بتقارن ببعض إزاي لما تبقى مليانة، والبحث متركز على مفاتيح قليلة (skew)، وبعدين يحصل churn، يعني مسح وإدخال كتير مع ثبات عدد العناصر؟

## المتحدث 2: الخوارزميات (2:00–4:00)
**Slide 3 — Six designs:** chaining · LP tombstone · LP backshift · Robin Hood · Swiss · cuckoo
**Slide 4 — Baselines:** std::unordered_map · Abseil · tsl::robin_map · libcuckoo (1 thread)

> الـ chaining بيعمل list لكل bucket. الـ linear probing بيدوّر على الخانة اللي بعدها، وعند المسح إما يسيب علامة tombstone أو يرجّع العناصر لورا (backshift). Robin Hood بيوزّع مسافات البحث بالعدل. Swiss بيفحص 16 خانة مرة واحدة بتعليمات SIMD. وcuckoo لكل مفتاح مكانين بس. وقارنّاهم بأربع مكتبات بنفس الـ hash function.

## المتحدث 3: تصميم التجربة (4:00–6:00)
**Slide 5 — Workload:** 2^19 slots · load 0.5–0.85 · uniform/Zipf · hit 100/50/0 · 0–20 churn cycles · integers + EN/AR titles
**Slide 6 — Rigor:** differential tests · 1 warm-up + 5 reps · identical traces · Wilcoxon + Holm

> قبل أي قياس الكود لازم يعدّي اختبارات مقارنة بـ std::unordered_map. العمليات بتتولّد قبل التوقيت وكل table بياخد نفس الـ trace. بنعمل warm-up وخمس تكرارات وناخد الـ median، وبنستخدم اختبار Wilcoxon مع تصحيح Holm عشان منقولش إن في فرق وهو صدفة.

## المتحدث 4: النتائج (6:00–8:00)
**Slide 7 — Geometric means (ns):** fresh lookup: Abseil 47.56, Swiss 47.87 · churn lookup: Abseil 54.29, Swiss 61.35 · insert: Swiss 108.43 · erase: LP tombstone 90.56
**Slide 8 — Churn and tail:** figure `churn_u64_uniform_85` · LP backshift p99 delete ≈ 2167 ns
**Slide 9 — SIMD ablation:** SSE2 / scalar time = 0.516, 192/192 instances

> على الجداول الجديدة Abseil وSwiss بتاعنا في الصدارة والفرق بينهم صغير جدًا. في تجربة الـ churn، Abseil كان متوسطه 54 نانو وبتاعنا 61. خلوا بالكم إن متوسط الـ churn على حالات مختلفة عن الـ static، فمبنطرحش الرقمين من بعض. أسرع insert كان Swiss، وأسرع مسح linear probing بالـ tombstones. والـ backshift كان عنده ذيل تأخير كبير في المسح. ولما شلنا SIMD من Swiss الوقت بقى تقريبًا الضعف.

## المتحدث 5: التحليل والخاتمة (8:00–10:00)
**Slide 10 — Why:** probes: Swiss hit ≈1.01–1.02 groups · cuckoo miss ≈2.0 buckets · LP miss ≈6.11–6.34 slots (theory 6.06)
**Slide 11 — Limits and answer:** one laptop, one thread · no cache counters · no single winner

> عدد المحاولات بيفسّر جزء من الصورة. Swiss غالبًا بيلاقي المفتاح من أول group. وlinear probing في البحث الفاشل عند حمل 0.7 قرّب جدًا من تقدير Knuth النظري. الخلاصة إن مفيش فايز واحد: الاختيار بيعتمد على نوع العمليات. وحدود الدراسة إنها على لابتوب واحد وthread واحد ومن غير قياس cache misses. شكرًا.

## أسئلة متوقعة
1. **ليه Wilcoxon مش t-test؟** مش بيفترض توزيع طبيعي، وبنقارن نفس الحالات في أزواج على log الوقت.
2. **ليه Holm؟** بنعمل مقارنات كتير، فاحتمال فرق كاذب بيزيد. Holm بيتحكم فيه وأقوى من Bonferroni.
3. **ليه المقارنة على الـ instances مش التكرارات؟** خمس تكرارات مستحيل تدّي p أقل من 0.0625 في اختبار two-sided.
4. **هل Abseil أسرع من Swiss بدلالة إحصائية؟** افتح Table "sig" وقول اللي فيها. 0.3 نانو في الـ static فرق صغير عمليًا حتى لو طلع significant.
5. **ليه backshift بطيء في المسح؟** بيلف على باقي الـ cluster ويعيد hash لكل مفتاح. ده تفسير من الكود، ومعزلناهوش بتجربة.
6. **ليه مقارنة libcuckoo مش عادلة تمامًا؟** مصمم لـ threads كتير، فبيدفع تكلفة locks حتى بـ thread واحد.
7. **هل الـ probes تتقارن بين الـ tables؟** لأ، الوحدة مختلفة: slot أو group أو bucket.
8. **لو المفاتيح كلها اتخبطت؟** open addressing وchaining يوصلوا O(n). cuckoo مش هيلاقي مكان ويعيد البناء أو يفشل.
9. **إزاي ضمنتوا إن الكود صح؟** differential tests وinvariants وحالات مسح وتصادم كتير.
10. **استخدمتوا AI في إيه؟** كتابة النسخ الأولى من الكود والسكربتات ومسودة الورقة، والتجارب إحنا شغلناها. (وكل واحد لازم يقدر يشرح الكود.)
