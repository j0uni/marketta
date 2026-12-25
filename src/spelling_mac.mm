#include "spelling.h"
#import <AppKit/AppKit.h>
#include <QString>

namespace
{
class MacSpellChecker final : public SpellChecker
{
  public:
	MacSpellChecker()
	  : checker([NSSpellChecker sharedSpellChecker])
	  , tag([NSSpellChecker uniqueSpellDocumentTag])
	{
		checker.automaticallyIdentifiesLanguages = YES;
	}
	~MacSpellChecker() override { [checker closeSpellDocumentWithTag:tag]; }
	Ranges check(const QString& text) override
	{
		Ranges ranges;
		@autoreleasepool
		{
			NSArray<NSTextCheckingResult*>* results =
			  [checker checkString:text.toNSString()
								 range:NSMakeRange(0, NSUInteger(text.size()))
								 types:NSTextCheckingTypeSpelling
							   options:nil
				inSpellDocumentWithTag:tag
						   orthography:nil
							 wordCount:nil];
			for (NSTextCheckingResult* result in results)
				if (result.range.location != NSNotFound)
					ranges.append(
					  { int(result.range.location), int(result.range.length) });
		}
		return ranges;
	}
	QStringList suggestions(const QString& word) override
	{
		QStringList words;
		@autoreleasepool
		{
			NSArray<NSString*>* guesses = [checker
				 guessesForWordRange:NSMakeRange(0, NSUInteger(word.size()))
							inString:word.toNSString()
							language:nil
			  inSpellDocumentWithTag:tag];
			for (NSString* guess in guesses)
				words.append(QString::fromNSString(guess));
		}
		return words;
	}
	void learn(const QString& word) override
	{
		[checker learnWord:word.toNSString()];
	}
	void ignore(const QString& word) override
	{
		[checker ignoreWord:word.toNSString() inSpellDocumentWithTag:tag];
	}

  private:
	NSSpellChecker* checker;
	NSInteger tag;
};
} // namespace

std::shared_ptr<SpellChecker> systemSpellChecker()
{
	return std::make_shared<MacSpellChecker>();
}
