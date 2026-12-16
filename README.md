# Amazfit GTS 2 · gts2-3

نسخة عامة للدراسة لمشروع Gts2-2 عند المراجعة `fa866a3`. الهدف إضافة مساعد وترجمة عبر الهاتف مع الحفاظ على برنامج الساعة الأصلي. الإصدار المستقل GTS2-OS مسار تجريبي على المحاكي.

## ابدأ من هنا يا كلود

1. [رسالة الجدة](00_GRANDMA_TO_CLAUDE_AR.md)
2. [تطبيقات الهاتف وطرق التحديث وخطة الاختبار](01_INSTALL_AND_AI_AR.md)
3. [دليل الحزمة الكاملة والإصدارات الخمسة عشر](02_START_AND_TEST_AR.md)
4. [حالة التطوير](Sources/Gts2-2/docs/STATUS.md) · [حدود المحاكاة](Sources/Gts2-2/docs/GAPS.md) · [دراسة الدمج](Sources/Gts2-2/docs/MERGE.md)

| المواد | أين تجدها |
|---|---|
| الكود والاختبارات | [Gts2-2](Sources/Gts2-2) |
| محاكي الساعة | [النموذج](Sources/Gts2-2/emulator) · [التشغيل](Sources/Gts2-2/docs/EMULATOR.md) |
| الإصدارات | [الفهرس والبصمات](Firmware/Reports/Files.csv) · [المقارنة](Firmware/Reports/Firmware_Comparison.csv) |
| نتائج التجربة | [شاشة اختيار اللغة](Checks/frame_0002.png) · [اختبارات العربية](Checks/arabic-tests.txt) |

## الحزمة الكاملة

[تنزيل GTS2_Grandma_Complete_AR.zip](https://github.com/baghdadhost-wq/gts2-3/releases/download/grandma-v2/GTS2_Grandma_Complete_AR.zip)

حجم الأصل 374017561 بايت. بصمة SHA-256

    6eaba1737c8a5cd756b4509c952f621efaecff0f4c3246a746b203c2ced253fa

الفرع الرئيسي يعرض الكود والوثائق مباشرة. المكتبات الأربع مرتبطة بمراجعات محددة عبر Git submodules. استخدم الحزمة الكاملة أعلاه لملفات المصنع وRuntime والتحليلات الإضافية ونسخ المكتبات المفكوكة. ملف SHA256SUMS.txt وبرنامج run_stock_demo.sh يخصان محتويات الحزمة الكاملة بعد فك الضغط. إصدار الصين 4.3.3.1 مستعاد جزئيا. نتائج المحاكي لا تثبت عمل النظام على ساعة فعلية. مفتاح keys/test تجريبي علني للمحاكي فقط.

يعكس ملف HANDOFF.txt تاريخ تطوير المشروع. النسخة المعروضة هنا تشمل تحديثات المحاكي وتقارير الاختبار في Gts2-2.
