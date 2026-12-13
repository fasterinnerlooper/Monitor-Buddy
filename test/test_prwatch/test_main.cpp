#include <unity.h>
#include <string.h>
#include "prwatch.h"

void setUp() {}
void tearDown() {}

static void test_failing_url() {
  char buf[256];
  TEST_ASSERT_TRUE(prSearchUrl(PR_FAILING, "octocat", buf, sizeof buf));
  TEST_ASSERT_EQUAL_STRING(
      "https://api.github.com/search/issues?q=is%3Apr+is%3Aopen+author%3Aoctocat+status%3Afailure&per_page=1",
      buf);
}
static void test_review_url() {
  char buf[256];
  TEST_ASSERT_TRUE(prSearchUrl(PR_REVIEW, "octocat", buf, sizeof buf));
  TEST_ASSERT_EQUAL_STRING(
      "https://api.github.com/search/issues?q=is%3Apr+is%3Aopen+review-requested%3Aoctocat&per_page=1",
      buf);
}
static void test_url_rejects() {
  char buf[256];
  TEST_ASSERT_FALSE(prSearchUrl(PR_FAILING, "", buf, sizeof buf));
  TEST_ASSERT_FALSE(prSearchUrl(PR_FAILING, "a b", buf, sizeof buf));
  TEST_ASSERT_FALSE(prSearchUrl(PR_REVIEW, "a&b", buf, sizeof buf));
  TEST_ASSERT_FALSE(prSearchUrl(PR_FAILING, "octocat", buf, 20));
  TEST_ASSERT_FALSE(prSearchUrl(PR_FAILING, nullptr, buf, sizeof buf));
}
int main() {
  UNITY_BEGIN();
  RUN_TEST(test_failing_url);
  RUN_TEST(test_review_url);
  RUN_TEST(test_url_rejects);
  return UNITY_END();
}
